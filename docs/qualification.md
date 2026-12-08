# Console qualification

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
The candidate also completed USB reruns of #24 and #524. The checked-in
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

## Topology-qualified RDRAM TYPE

The opt-in [TYPE checker](memory-map.md#topology-qualified-rdram-type)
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


## Preposted graphics at the second VI deadline

The [preposted graphics companion](rdp.md#preposted-graphics-at-the-second-vi-deadline)
was built with libdragon `e356bf3f56f7`. Two direct NTSC
SummerCart64 cold boots with Expansion Pak and four neutral
ports each passed all 27 arms. The measured bands pool the same
schedule across three visits per boot. In all arms the real
graphics release, SP/DP assertions and ACKs precede CPU work.

| Schedule | Graphics post minus second VI post | First VI receive minus second VI post | Second token taken |
| --- | ---: | ---: | ---: |
| Preposted, work at +577,000 | −534,016…−533,739 | −6,044…−5,524 | 2 |
| Preposted, work at +608,000 | −535,453…−533,924 | +23,415…+25,116 | 3 |
| Held before VI, work at +545,000 | −8,664…−8,538 | −8,538…−8,450 | 2 |
| Held after VI, work at +545,000 | +5,260…+5,508 | +5,330…+5,597 | 3 |

All intervals are CPU Count. The preposted +577,000 and +608,000
arms each take just 71–100 Count to receive the queued graphics
token. The late walk still occupies the CPU at the second VI, so
the first token survives and the second VI post drops. In the
+545,000 held-after arm the CPU instead waits for the software
graphics post. DP has already been ACKed. With the +608,000
walk both held controls have graphics queued at receive entry,
including the one published just after the second VI post.

| +577,000 preposted, Count | N64 | ares minus N64 | Mupen minus N64 |
| --- | ---: | ---: | ---: |
| CPU wall workload | 200,398…201,072 | +34,152…+35,313 | +28,909…+30,167 |
| Launch beam to second raw MI.VI | 1,283,818…1,284,206 | −1,007…+1,742 | −2,006…+896 |
| Launch beam to second VI post | 1,284,176…1,284,457 | +793…+1,654 | −221…+821 |
| First VI receive minus second post | −6,044…−5,524 | +33,174…+33,853 | +28,894…+29,634 |

Both pinned engines pass the checksum, render, interrupt and
queue-consistency checks. Both take token 3 at the +577,000
preposted point with the longer measured walk. The archive keeps
raw edges and post brackets separately and records the signed
residuals for every schedule under lock `f48b11acb7a1`.

In the motivating q124→125 direct SC64 events probe, the already
queued graphics receive took 412 Count and first VI return
preceded the second observed post by 16,176 Count. The exact
native return-minus-post residuals were −51,388 on ares and
−180,446 on Mupen. The game script residuals were −45,974 and
−176,837. The second software post moved +18,341 and +16,192 from
the same controller request. Those observers establish the
game's software timing. The standalone timings come from the
authored walk, fill and mailbox.

ROM `fd6e58ea718cd0f7de75a532bf0d14c2d312945f8fcf2de46bb00dbc88326622`
indexes the cold USB frames, exact pinned native packets, signed
comparisons and motivating receipt pins. The three earlier mailbox
cartridges retain identical loadable ELF segments.

The baseline `a6e2995` and repeated candidate `604a5ff` default
cold batches match all 873 results by ID. The first candidate
recorded the existing #1137 timing outlier. Its retry sampled
`270118/1E8` with MI.DP clear at +172…+213 Count against the
+192 upper bound. The archived pre-change boot at `e491f87`
has the same flag and +172…+212 Count sample. The current default
ROMs differ in their loadable data by seven displayed revision
bytes. The archive keeps both candidate runs and the baseline.


## Single-triangle RGBA4 raster controls

The three [single-triangle variants](rdp.md#single-triangle-raster-controls)
use the prior direct SummerCart64 scouts as their references. Each
rebuilt cartridge was verified once on an independent NTSC direct
cold boot with Expansion Pak and four neutral controllers. The
new builds agree with the scouts on the whole-image, first-word,
terminal DPC, marker and MI.DP observations. Raw Count brackets
remain measurements for each build.

| Authored variant | N64 color words changed | Whole-image hash | First color word | Settled target/successor STATUS |
| --- | ---: | --- | --- | --- |
| `moving-short` | 0 | `185FDDC5` | `AD858B85` | `0A0/0E0` |
| `moving-long` | 0 | `185FDDC5` | `AD858B85` | `160/760` |
| `step-long` | 10 | `DD1F3F22` | `AD858B85` | `080/080` |

The moving-major short successor fetches through its END. The
long successor leaves the old CURRENT parked with both pending
bits set. Neither successor paints or raises MI.DP. The stepped
control changes words 10–19 and completes both FullSyncs with a
painted successor. All depth and color guards pass.

The selected Mupen `553ad084afc6` and the Angrylion trial
`8a6ce760dfd0e` use the same core and RSP under lock `f48b11acb7a1`.
Both write 14 words in each moving-major arm, yielding hash
`CAB34546` and first word `51C6E3A7`. The opt-in trial matches the
terminal FIFO, marker and IRQ observations in both arms while the
raster check still fails. Both Mupen configurations miss the
stepped control's ten-word footprint and successor. Selected ares
preserves the moving-major color correctly and differs on FIFO
or successor fields. It also misses the stepped control.

ROM `36b223deaec8fa111681f5528b92911c56cc7381507a8b598637192a223daccb`
indexes all three rebuilt cartridges, the earlier scout payloads
and receipts, and the exact selected and opt-in results. The five
existing cartridge builds retain byte-identical loadable ELF segments
and their previous console packets pass the updated checker.

The candidate default cold batch at `0448107` and the repeated
baseline at `e491f87` match all 873 outcomes by ID. The first
unchanged baseline recorded the existing #1137 first-extension
timing outlier. Its retry caught `270118/1E8` with MI.DP clear
at +172…212 Count against the +192 upper bound. Both baseline
transcripts and the candidate transcript are retained.


## Independent write-allocate and victim placement

The [standalone victim placement cartridge](memory.md#independent-write-allocate-and-victim-placement)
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


## RGBA4 FILL triangle writeback and fetch backpressure

The [five standalone variants](rdp.md#rgba4-fill-triangle-writeback-and-fetch-backpressure)
use libdragon `e356bf3f56f7`. They were each run on two independently
cold-booted NTSC SummerCart64 direct visits with Expansion Pak and four
neutral controllers and 5.021–5.028 seconds off.

The two-triangle arms first draw a one-column RGBA4 triangle and then
offer a clipped, reversed-Y RGBA4 triangle in the same command list.
The first triangle changes 16 words (11–26), including two masked
edges. Word 11 changes from `B1CDE87E` to `B1CDE3A7` and word 26
from `B7A4FBA3` to `51C6E3A3`. The intervening words are all
`51C6E3A7`. The same footprint appears in the write-only control.
The second triangle leaves the footprint intact. The combined
arm witnesses writeback and a persistent stall at distinct primitives.

The short list fetches through END and settles at STATUS `0A0`.
Its successor also fetches through END and holds `0E0`, the clear
marker and no raw MI.DP. The long list parks CURRENT at START + `140`
with STATUS `160`. Offering the marker sets both valid bits and
leaves CURRENT unchanged, STATUS `760`, the marker clear, and MI.DP
clear through the second 80 ms hold. The final target snapshots
open at +3,750,003 and +3,750,004 Count after the END-write brackets.
The write-only, NOP and RGBA16 controls finish both ranges
with STATUS `080`, a painted marker and independent MI.DP assertions
followed by ACKs. All ten boots keep depth and guard words intact.

Pinned Mupen `553ad084afc6` and ares `3b2b44684681` used lock
`f48b11acb7a1`. Both reproduce the 16-word masked write and complete the
write-only control. Both fetch the entire long list and assert MI.DP,
settling at STATUS `080` on Mupen and `0E0` on ares. Neither preserves
both pending latches on the subsequent offer. The short ares replay
paints the successor with MI.DP clear. The short Mupen replay misses
the successor's terminal cursor. Both complete the RGBA16 control's
interrupt sequence. The N64 changes 27 color words there, Mupen 53,
and ares zero. The NOP control agrees in both engines.

The long cartridge SHA-256 is
`be022238852846600949b4a6c6d1efc436fbff7e0a64ba0b2340688babc74a56`.
The validation archive under that hash retains the five ROMs and ELFs,
ten raw SC64 packets with independently verified USB frames, ten raw
native packets with loaded component identities, and decoded readings.
The independent full default cold batches on baseline `0b1bfb9` and
candidate `df02667` each reported 873 rows with identical outcomes by ID.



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

[Fixture and decoder](memory.md#cached-byte-stores-under-aa-scanout).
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
[CPU fixtures](cpu.md#wide-integer-and-control-flow-checks) · [SI fixture](si.md#si-completion-during-cpu-polling)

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

## Conditional second graphics yield under visible scanout

Two independent direct SummerCart64 NTSC cold boots of
`d4e1022ed34aafff9abf57737d9dda2886fea030466fa25785038e135881d2ad`
used an Expansion Pak, four neutral controllers and libdragon
`e356bf3f56f7`. Each boot passed six reciprocal trials. The long
wrap and linear arms gave yield/yield/final. The short wrap gave
yield/final and skipped the third graphics release. It still ran
both audio slots. Their actual release brackets span
+9,082…+9,384 and +58,524…+58,859 Count from the beam anchor,
across all arms. All command hashes, color/depth, guards and
separate SP and DP acknowledgments match.

In every live wrap, RSP logged the lower START and first lower END
before request two. At yield two, CURRENT still had 3,136 upper
bytes unread and both valid bits were set. At the third release,
2,896 upper bytes remained with both bits set. The first lower
END was superseded by final END before a lower acceptance was
sampled. The linear control observed all four accepted END values
with the same commands. The CPU did not sample equality with the
upper END on these visits. Its first successor sample still saw
PIPE_BUSY and the upper depth witness at `2B00`. The completed
upper depth is `2A00`. These are separate fetch and render
observations.

| Arm | Second yield minus request 2 | Final SP minus request 2 | First lower END offer to successor CURRENT | Terminal CURRENT to raw DP |
| --- | ---: | ---: | ---: | ---: |
| Live wrap | +12,353…+12,944 | +35,161…+36,785 | +649,741…+652,189 | +24,378…+26,303 |
| Live linear | +12,323…+13,103 | +35,218…+37,028 | +649,750…+651,882 | +24,381…+25,920 |
| Short wrap | — | −9,273…−8,373 | +649,026…+651,350 | +24,759…+27,501 |

All intervals are Count brackets. Under lock `f48b11acb7a1`,
Mupen `553ad084afc6` completes both long arms before request 2
and has admitted the lower range by that request in the wrap arm.
Ares `3b2b44684681` makes both long yields and retains the lower
latches at the third release. Its matched live-wrap successor
interval is −275,620…−272,629 Count versus hardware, and its
terminal CURRENT to raw DP interval is −12,634…−9,245 Count.
Both engines match the command and render checks.

The repeated default baseline at `99602c2` and candidate at
`a25e80f` match all 873 cold outcomes by ID. The initial unchanged
baseline had the previously observed #1137 first-extension miss,
`270058/1E8`. The exact-ROM repeat passes. The archive includes
both baseline transcripts. The default loadable images differ
only in the displayed revision.

The q116 title probe motivates the checkpoints. The recorded
deadlines, surfaces and console bands come from this independent
fixture. The exact ROM, signed comparisons, raw packets and default
startup transcripts are retained in
`Accu64Validation/runs/d4e1022ed34aafff9abf57737d9dda2886fea030466fa25785038e135881d2ad/`.
[Fixture and decoder](rdp.md#conditional-second-graphics-yield-under-visible-scanout)

### Fixed-END drain during the first audio slot

The extended `rdp-second-yield.z64` ROM
`7de0f6a4a044de4984bfc2f4c0318a727a9a7ec586e0c63e257d41d803c682cf`
passed all 14 arms on each of two cold direct NTSC SummerCart64
boots with libdragon `e356bf3f56f7`, Expansion Pak and four neutral
controllers. It retains the original long wrap, long linear and
short-wrap controls. The four added arms hold the accepted
8,640-byte upper prefix from the first yielded SP observation to
the sample before graphics resumes. During that interval both
pending latches are clear, raw DP stays clear, and the RSP ledger
contains only the first END offer. START/END is `02D000/02F1C0`
at both samples. The draw arms move CURRENT from `02D140` to
`02D230` with STATUS `160` or `168`.

| Prefix and first slot | Sample-to-sample Count | Unread at yield | CURRENT advance | Unread before resume |
| --- | ---: | ---: | ---: | ---: |
| Draw, audio body | 69,013–69,490 | 8,320 | 240 | 8,080 |
| Draw, halted sham | 67,807–69,126 | 8,320 | 240 | 8,080 |
| NOP, audio body | 69,278–69,740 | 0–128 | 0–128 | 0 |
| NOP, halted sham | 68,726–69,734 | 0–128 | 0–128 | 0 |

The active body reached its raw SP edge 51,706–52,485 Count
after release. The clock from the first slot write to graphics
resume was 65,361–65,633 Count across the four arms. Draw
audio-minus-sham cursor advance and pre-resume depth differences
were both zero. Draw-minus-NOP pre-resume unread distance was
+8,080 bytes with either slot. The drawn depth word changed
from `FFFC` to `3800` in every visit. The NOP prefix retained
`FFFC` through resume. Both prefixes still reached identical
completed color and depth hashes through the shared suffix.
The reference check uses the reciprocal console packets for
signed and absolute observations, with the SP, DP, ledger and
render checks reported separately.

Ares `3b2b44684681` under lock `5e19a1ab18a1` begins the
draw aperture with the same 8,320 bytes unread, advances 480
bytes, and still reads `FFFC` before resume. Mupen `3911fe1f1f69`
has reached the first END at the yielded SP sample and reads
the prefix's final depth `1900` at both cuts. Both pass the
functional and final-render verification on the extended ROM.
These results describe the authored shaded-Z and NOP prefixes.
The q116 title probe motivates the placement and interval.

Cold default runs at `e316095` and `b82736d` match all 873
outcomes by ID. The default load images differ only in the
displayed revision. The updated decoder also verified both
cold packets of the earlier conditional-yield ROM.

Exact cartridges, raw console and native packets, signed bands,
and the prior conditional-yield references are archived under
`Accu64Validation/runs/7de0f6a4a044de4984bfc2f4c0318a727a9a7ec586e0c63e257d41d803c682cf/`.
[Fixture and decoder](rdp.md#conditional-second-graphics-yield-under-visible-scanout)

### Transient depth at matched CURRENT

Extended `rdp-second-yield.z64` ROM
`4f59c6756d9723702b81af8c7b05c0033a63bb2daa927d5241c932085a8f157f`
passed all 46 arms on each of two direct SummerCart64 NTSC cold
boots. Both used an Expansion Pak, four neutral ports and libdragon
`e356bf3f56f7`. Each boot captured all 64 exact CURRENT apertures
with raw MI.DP clear. The addresses are +560 and +800 bytes from
START, or +240 and +480 from the sampled first-yield cursor in all
physical publication arms.

| Z mode and cursor advance | Early / middle / late depth | Count from beam anchor |
| --- | --- | ---: |
| Writes enabled, +240 B | `3900/3900/3900` in 27 of 32, `3800/3900/3900` in 5 | 34,460–49,909 |
| Writes enabled, +480 B | `3800/3800/3800` in all 32 | 66,589–96,323 |
| Writes disabled, +240 B | `FFFC/FFFC/FFFC` in all 32 | 29,253–38,652 |
| Writes disabled, +480 B | `FFFC/FFFC/FFFC` in all 32 | 55,266–73,469 |

The early-row transition at the +240 cut occurs with upper color
and lower depth. Both VI modes and both address regions are
represented in the matrix. The untouched guard always reads
`38E7`. Final color, depth, list and ACK checks passed. The original
short, linear and audio/sham arms remain part of the cartridge.

Selected ares `07f7bfc` (executable `be161b0ad9d9`) captured
both exact CURRENT values and read `FFFC` at every transient
sample. Its packet is byte-identical to the replay on the earlier
`3b2b44684681` build. Selected Mupen `3911fe1f1f69` already
reached the held END at the sampled yield. Its depth reads are
retained as unmatched CURRENT observations. Both engines passed
the final render and interrupt checks. The old `7de0f6a4` captures
and the separate retirement-fence receipt retain their own
sampling schedules.

Exact packets, pins and signed reference comparisons are in
`Accu64Validation/runs/4f59c6756d9723702b81af8c7b05c0033a63bb2daa927d5241c932085a8f157f/`.
[Fixture and decoder](rdp.md#transient-depth-at-matched-current)

#### Reciprocal scanout origin at matched CURRENT

Two cold direct NTSC SummerCart64 boots of
`1af335e0d1160fcd7cb860c150f59caab50ba9b1ee6cf5d79fe2b41c142fa71c`
passed all 78 arms each. Both used an Expansion Pak, four
neutral ports and libdragon `e356bf3f56f7`. Both captured all
128 exact CURRENT samples per boot with raw MI.DP clear.
START+560 and +800 were +240 and +480 from the sampled
first-yield cursor in every publication arm. The list
addresses, surface addresses, guards, final hashes and
interrupt ACKs passed. VI_ORIGIN read back as physical
`06D800` or `26D800` before and after the recorded work.

These bands pool both visits and boots across all four
color/depth placements. Each origin interaction is the
high-origin visible-minus-blank interval minus the equivalent
low-origin interval at the same layout and Z mode.

| Z writes | Cut | Lower visible minus blank | Upper visible minus blank | Origin interaction |
| --- | --- | ---: | ---: | ---: |
| On | START+560 | +3,963…+5,736 | +3,819…+5,731 | −917…+891 |
| On | START+800 | +8,574…+10,655 | +8,196…+10,645 | −910…+920 |
| Off | START+560 | +2,935…+4,078 | +2,733…+3,989 | −1,196…+1,054 |
| Off | START+800 | +6,294…+7,577 | +5,931…+7,153 | −1,625…+823 |

All Z-on origin interactions include zero. At START+800,
three of sixteen Z-off intervals are wholly negative.
Both second visits with upper color and depth repeat the
negative sign (pooled −1,239…−330 Count). Every origin
interaction measured from START+560 to START+800 includes
zero in both Z modes. The bulk visible penalty survives
swapping the origin in all surface placements. The fixed
command region leaves command-fetch contention and shared
bus service possible contributors.

With Z enabled, eight START+560 samples see `3800` in the
early row followed by `3900/3900`. The others see
`3900/3900/3900`. At START+800, 63 of 64 enabled samples
read `3800/3800/3800`. One upper-origin visible sample with
lower color and upper depth reads `3700/3800/3800`.
All disabled samples stay `FFFC`, and the guard stays
`38E7` throughout.

Selected ares `07f7bfc` (executable `be161b0ad9d9`) captures
all 128 exact apertures and reads `FFFC` at each. At START+800
its visibility penalty spans +265…+514 Count with Z writes
and −281…+338 without, across both origins. Mupen core
`909f72251692` passes the endpoint checks and skips both
exact cursor cuts. The comparison uses lock `610540fd6873`.

The two startup scout packets retain a first-visit control
SIG0 request that arrived 106 Count outside its original
upper aperture. The finalized ROM warms the observer
before scoring, with the same deadline check. The original
`4f59c675` fixture retains identical ELF load segments.
Cold default runs at `ab2a53b` and `b37653c` agree on all 873
outcomes by ID. Their default load images differ only in the
displayed revision.
Exact packets, pins and signed contrasts are archived under
`Accu64Validation/runs/1af335e0d1160fcd7cb860c150f59caab50ba9b1ee6cf5d79fe2b41c142fa71c/`.
[Fixture and decoder](rdp.md#reciprocal-scanout-origin-at-matched-current)

#### Textured draw placement at matched CURRENT

Two cold direct NTSC SummerCart64 boots of
`5a8634f9419af2e5b754a7e552517fdd3080a19633aa7ab9d5898af2d45edee9`
passed all 142 arms each with an Expansion Pak, four neutral ports
and libdragon `e356bf3f56f7`. Each boot captured 128 exact 0F and
128 exact 0D apertures with MI.DP clear. The 0F cuts START+640 and
+800 are 240 and 400 bytes past the first-yield cursor. A cold scout
targeting START+560 had already reached +640 at that sample in all
64 textured arms. The reciprocal 0D corners retain START+560 and
+800. Both opcodes keep the 208×52 old-lobe footprint and identical
group sizes and END offsets. The eight-texel source, command hashes,
color, depth, guards and ACKs passed for both boots.

At START+800, these signed CPU Count bounds pool both boots and
visits. The shared-minus-split contrast holds color fixed and moves
depth. The visibility contrasts hold both surfaces fixed.

| Z writes | Shared minus split, blank | Shared minus split, visible | Visible minus blank, lower origin | Visible minus blank, upper origin |
| --- | ---: | ---: | ---: | ---: |
| On | +16,999…+17,995 | +16,926…+18,863 | +10,813…+12,935 | +9,084…+10,819 |
| Off | +4,043…+5,184 | +5,261…+6,803 | +7,712…+9,913 | +6,761…+8,977 |

For Z writes on, moving VI_ORIGIN up by 2 MiB reduces the visible
penalty by 686–3,851 Count at START+800. The same reciprocal
contrast with writes off is −2,363…+67 Count. Both layouts still
show a positive visibility penalty at both origins. Z compare
stays enabled in both Z modes. The measured progress intervals
apply to this footprint, list and scanout setup.

Exact ares `07f7bfc` (executable `be161b0ad9d9`) captures both
0F cuts in every arm. At START+800 its shared-minus-split spans
−130…+128 Count and its visibility contrast spans −67…+307 Count
across Z settings. Both emulators pass final data and guards.
Mupen core `909f72251692` skips the exact cuts on this ROM. Native
captures use lock `610540fd6873`. Raw Count, accepted END,
CURRENT, STATUS, depth and interrupt records are retained with the
signed comparisons in
`Accu64Validation/runs/5a8634f9419af2e5b754a7e552517fdd3080a19633aa7ab9d5898af2d45edee9/`.
Rebuilt `4f59c675` and `1af335e0` ELF load segments match the archived
cartridges. Cold default batches at `13084f6` and `0de45c4` agree on
all 873 stable IDs. The loaded default images differ only in the
displayed revision. [Fixture and decoder](rdp.md#textured-draw-placement-at-matched-current)

#### START_GCLK at matched CURRENT

The host decoder rechecked the archived cold `4f59c675`
and `1af335e0` packets and their exact ares `07f7bfc`
replays. Each ares cut was compared with eligible console
states from the same cursor, visit and layout. The layout
includes the programmed scanout origin.

| ROM | Exact cut | SC64 bit set | ares bit set | ares cuts outside the observed SC64 states |
| --- | --- | ---: | ---: | ---: |
| `4f59c675` | START+560 | 12/64 | 32/32 | 23/32 |
| `4f59c675` | START+800 | 18/64 | 32/32 | 20/32 |
| `1af335e0` | START+560 | 12/128 | 64/64 | 54/64 |
| `1af335e0` | START+800 | 22/128 | 64/64 | 43/64 |

The compared ares Count brackets are disjoint from their
console counterparts in both captures. The comparison
retains the launch and surrounding VI_CURRENT witnesses.
The result establishes a status difference at matched
CURRENT. Its dependence on arrival time is open. Mupen
has no eligible exact cuts on these captures, so its
START_GCLK status remains unscored here.

Both console packets per ROM pass the separate status
check against their observed states. A one-bit mutation
changes only the status score. The full-suite hardware
gate at `95e5ca4` was reverified across all 873 IDs.
The scoped ROM load images match the archived fixtures
and the default load differs only in the displayed
revision. The offline receipts and signed comparisons
are in `Accu64Validation/runs/rdp-start-gclk-4f59c675-1af335e0/`.
[Fixture and decoder](rdp.md#transient-depth-at-matched-current)

## Cached halfword publication across a conflict

Two direct SummerCart64 NTSC cold boots of
`124870ec740bc8746ffa3d4991d054d1c2fc5225c4bfbd4ba7b10ea413b3053b`
passed eight reciprocal arms each. Both used an Expansion Pak,
four neutral controllers and libdragon `e356bf3f56f7`. The cached
SH changed `719435B2` to `71946A1D`. Uncached backing and the first
RSP DMA both retained `719435B2`. After the same-index load, both
the backing and the second DMA had `71946A1D`. After the
different-index load they retained `719435B2`.

The RD64B issue-to-raw-MI.SI brackets span 26,220–26,435 Count.
The first raw SP is 28,675–28,987 Count after RD64B issue. The
CPU records its readback after the raw BREAK edge and ACKs each
completion separately. Source and destination guards, terminal
PC and DMA cursors passed. Both selected native engines matched
the data and event checks. The test retains signed timings and
separate SI and SP brackets from each run.

The exact ROM and packets are in
`Accu64Validation/runs/124870ec740bc8746ffa3d4991d054d1c2fc5225c4bfbd4ba7b10ea413b3053b/`.
[Fixture and decoder](rsp.md#cached-halfword-publication-across-a-conflict)

The cold default runs at `e860b48` and `c11eabd` match all 873
outcomes by ID. The default load images differ only in the displayed
revision.

## One 320-byte refill across staged cache evictions

Two independent cold direct NTSC SummerCart64 boots of
`50d4b9ee533d9ef27d7aee989bc3ff4ef7aab17e3fbfc6b437df9f8ec1eabd88`
completed all 96 arms each with an Expansion Pak, four
neutral ports and libdragon `e356bf3f56f7`. Each boot swept
the same 16 RSP delays in both orders. The no-conflict DMA
always returned old backing. The fully published DMA always
returned new data. In the overlap arm the final backing
contained the six evicted lines followed by 14 old lines.
Both boots passed terminal cursors, tags, guards, BREAK and
raw MI.SP acknowledgement.

The overlap arms yielded 23 mixed outcomes across both boots.
Each mixed result had a whole-line new prefix followed by
old words. No observed line split at a word boundary. These
are the new byte counts, pooled over four visits per delay.

| RSP delay iterations | New bytes in the 320-byte DMA |
| ---: | ---: |
| 0 through 56 | 0 |
| 64 | 16 |
| 72 | 0 or 16 |
| 80 | 16 or 32 |
| 88 | 48 |
| 96 | 32 or 48 |
| 112 | 64 or 80 |
| 128 through 256 | 96 |

At delay 88, all four transfers copied 48 new and 272 old
bytes. The fourth cached LW was bracketed at +275 to +326
Count from release and the RSP loop recorded 13 to 20 BUSY
reads. CPU polling starts after the six loads. At this delay,
issue, clear and raw SP were already visible on the first
poll, so their Count intervals overlap. At delay 256, the
issue strobe lies at +711 to +853 and the drain strobe at
+794 to +951 Count. The CPU load brackets and complete
per-arm signal, IRQ and payload records are retained.

On the same ROM, pinned ares `be161b0ad9d9` (source
`07f7bfc`) passes the coarse sweep and begins reading new
data by delay 56. At delay 88 its two visits read 48 and
64 new bytes. Mupen core `909f72251692` passes the data
guards and returns old data in all 32 overlap arms. Its
RSP BUSY loop takes zero iterations throughout the sweep.
The native runs use lock `610540fd6873`. The console
qualifies this synthetic schedule and its measured variance.

Raw reports, exact component pins and signed intervals are in
`Accu64Validation/runs/50d4b9ee533d9ef27d7aee989bc3ff4ef7aab17e3fbfc6b437df9f8ec1eabd88/`.
The shorter `sp-cache-conflict.z64` rebuilds byte for byte
as the qualified `124870ec` cartridge. Cold default batches
at `f9281b5` and `7c5dd22` agree on all 873 stable IDs.
The default load images differ only in the displayed revision.
[Fixture and decoder](rsp.md#one-320-byte-refill-across-staged-cache-evictions)

### Single-read SP refill apertures

Two independent cold direct NTSC SummerCart64 boots of
`66c439c442e5a1a60add852ca69c36574e00f8c71316d8c9d693d6c70f0a4db8`
passed all 750 repetitions each with an Expansion Pak,
four neutral ports and libdragon `e356bf3f56f7`.
The donor at `03E000`, six cache indices, RSP program and
uninstrumented CPU load body carry over from `50d4b9ee`.
The companion repeats phases 7–11 in both orders and keeps the
old, overlap and fully published uninstrumented payload controls.
The qualified parent rebuild has identical ELF load segments.

The table pools phase 9 with the conflicting CPU loads.
Count is relative to SP release. Each issue or drain window
uses two separate STATUS repetitions in the same visit.
The cursor/LEN rows are independent single-read repetitions.
Each active cursor offset is relative to the donor.

| Observation | Direct SC64, two boots | Detached Mupen, 16-byte publication |
| --- | ---: | ---: |
| Issue witness | +208 to +319 Count | +180 to +223 Count |
| First sampled interior DRAM cursor | +128 or +256 bytes at +279 to +332 Count | +64 bytes at +243 to +258 Count |
| Drain witness | +324 to +402 Count | +243 to +294 Count |
| Sixth CPU load close stamp, no timed read | +405 to +449 Count | +383 to +385 Count |
| New DMA bytes, no timed read | 16 or 48 | 96 |

At the slot after the third CPU load, the physical RD_LEN
reads returned `0B8` at +278 to +300 or `038` at +279
to +320 Count. The interior DRAM values across the tested
phases were `03E080` and `03E100`. These are observed readback
steps at the measured apertures. At phase 9 the single STATUS
read after the third load moves the sixth CPU close stamp by
−6 to +37 Count versus the register sham. The no-read arms
provide the independent load timing and payload comparisons.

The phase-9 no-conflict sixth load closes at +318 to +319 on
SC64. The conflicting-minus-no-conflict close contrast is
+86 to +131 Count without a timed read. The corresponding
cross-repetition drain contrast allows −161 to +80 Count.
The detached trial is early on both the drain and the sixth
load relative to the console. The console brackets leave
the isolated SP service change under conflicting loads open.

Pinned ares `be161b0ad9d9` captures a phase-9 overlap cursor
at +128 bytes and +280 to +302 Count on its first visit.
The selected Mupen core `909f72251692` has no interior
cursor samples. The detached core and RSP hashes
`53b3f03c8489` and `1201b9e95f1b` match the earlier
publication trial. With its options off, the aperture
packet matches the selected Mupen packet byte for byte.
The archived reports include raw per-read Count, all
signed CPU comparisons and the exact build pins at
`Accu64Validation/runs/66c439c442e5a1a60add852ca69c36574e00f8c71316d8c9d693d6c70f0a4db8/`.
The first default candidate boot reproduced the documented
`#1160` four-row list-placement timing outlier. Its reverse
CURRENT contrast was −79 to +1 Count against the −700 to −50
band. The exact candidate repeat at `94f0294` agrees with
main `958ef2b` on all 873 stable IDs. The default load images
differ only in the displayed revision. The archive retains
the first transcript and both accepted complete startup batches.
[Fixture and decoder](rsp.md#single-read-refill-apertures)

### Staged refill with clean and dirty victim placement

Standalone ROM
`12bd01f40639a816e93eb7e1d6e5dd0c1e41f4b7c817dd08e49e4fc70bcbadb7`
completed all 304 arms on each of two direct NTSC SummerCart64
cold boots with an Expansion Pak, four neutral ports and libdragon
`e356bf3f56f7`. Both reciprocal visits keep the 320-byte source
at `03E000`, destination at DMEM `0380` and 88-iteration RSP
delay. The CPU always demands the same six lines at `040000`.
The two possible victim rows are `03E000` and `042000`.

The CPU holds all six Count brackets in registers and issues only
cached instructions until +1,024 Count after the release stamp.
Every first SP_STATUS read after that wait saw the RSP signaled
and halted. All tag, guard, cursor, raw IRQ and ACK checks passed.
Both dirty placements write back the same six indices. The
DMA-off shams leave DMEM intact. DMA-on with clean victims or
dirty victims at `042000` returns all 320 old source bytes.

The table uses fixed RSP work and moves only the CPU launch
deadline. Each selected deadline gives the same longest load
in both dirty DMA-on placements, both visits and both boots.
The signed columns use the separately timed DMA-off arm at
the same phase, visit and victim placement.

| CPU deadline (Count) | Longest LW | Donor dirty, DMA minus off (Count) | Other row dirty, DMA minus off (Count) | New bytes from dirty donor |
| ---: | ---: | ---: | ---: | ---: |
| +120 | 6 | +19 to +20 | +22 to +23 | 64 |
| +152 | 5 | +21 to +22 | +22 to +23 | 48 |
| +200 | 4 | +19 to +21 | +22 to +23 | 32 |
| +232 | 3 | +19 to +20 | +22 to +45 | 16 |

Across the full sweep the dirty donor returns 0–96 new bytes.
The disjoint dirty controls retain the phase-dependent
slowdown with an entirely old DMA payload. The clean controls
also have a smaller slowdown. At +200, loads 5 and 6 add
11–13 Count across both clean victim placements. The
decoder keeps the per-load clean/dirty and DMA/sham differences
and their signed interactions separate from the copied words.

Selected ares `be161b0ad9d9`, selected Mupen core
`909f72251692`, and the detached 16-byte Mupen worker
(`53b3f03c8489` core, `1201b9e95f1b` RSP) pass all
functional checks under lock `610540fd6873`. They all give
35 Count for dirty loads 2–6 across the sweep and have no
moving timing penalty in the two dirty placements. Of the
26 phase/visit pairs with a mixed donor payload on at least
one cold boot, ares matches four exact 320-byte payloads.
Both Mupen modes match zero. The detached worker's disabled
packet equals the selected Mupen packet byte for byte.

The post-burst CPU signals are retained with their full observation
slack. The six load brackets and completed payload are the timing
and publication evidence. The separately qualified single-register
aperture ROM remains an independent control and rebuilds with
identical load segments. The archive also keeps the initial scout,
whose trace stores follow its final LW immediately.

Raw packets, wire frames and signed per-load contrasts are in
`Accu64Validation/runs/12bd01f40639a816e93eb7e1d6e5dd0c1e41f4b7c817dd08e49e4fc70bcbadb7/`.
The cold default batches for `e6ed350` and `89e78ec` match
all 873 stable IDs. The default load images differ only in the
displayed revision.

[Fixture and decoder](rsp.md#staged-refill-with-clean-and-dirty-victim-placement).

## Incremental RSP END offers under scanout

ROM `3cac29fb560c0ab1652d23c78470accf036c24a1813fc3972d21ce84bc74300b`
from `d5c9640` used libdragon `e356bf3f56f7`. Two independent
SummerCart64 direct NTSC cold boots with Expansion Pak and four
neutral ports completed 48 trials each. All four END values were
sampled in every trial. The RSP's local offer log, scalar checksum,
finish tag, raster markers, color and depth hashes, guards and
independent SP/DP acknowledgments matched across visits.

Every hardware drawn wrap retained both pending latches with
CURRENT in the upper range after a lower END. At BREAK all drawn
arms had accepted the final END and held 6,600 bytes unread.
The first three phase-targeted draw samples recorded 6,600,
6,360–6,600 and 6,120–6,360 bytes with raw MI.DP clear. At +750,000 Count,
both visibility arms still had commands unread:

| Drawn wrap | Unread at late cut | Final END to raw DP, Count | BREAK to raw DP, Count |
| --- | ---: | ---: | ---: |
| Line 114, blank | 1,864–2,024 | +949,170…+963,916 | +946,356…+961,099 |
| Line 114, visible | 2,664–3,144 | +1,068,976…+1,125,931 | +1,066,162…+1,122,759 |
| Line 242, blank | 1,864–2,024 | +949,173…+982,349 | +946,353…+979,532 |
| Line 242, visible | 2,664–2,904 | +1,068,977…+1,083,725 | +1,066,161…+1,080,908 |

Matched visible-minus-blank BREAK-to-DP intervals are
+105,063…+176,403 Count at line 114 and +86,629…+133,533 at 242.
All NOP controls observe raw DP before BREAK and drain before the
first fixed checkpoint. The draw/linear control executes the same
draw commands through successive ENDs. The result records the
independent clocks of the RSP producer, DPC command fetch, and
FullSync publication. The timing bands come from these authored
console trials. The SM64 pause observations motivate the comparison.

Under lock `7b310d87f6bd`, ares `d8fd64327938` retained both valid
bits, saw 6,600 bytes unread at BREAK, and overlapped every physical
producer bracket. It had zero unread bytes at the late cut and
showed no resolved visible-minus-blank BREAK-to-DP delay.
Mupen `886c0d323f4a` had all four values in the local offer log
and sampled neither pending latch in drawn wraps.
Its first END was absent from the CPU samples, and its sampled
release-to-BREAK interval for wraps was +2,819…+3,470 Count
versus N64 about +12,000…+12,700. Its draw-wrap raw DP was
197–820 Count before BREAK, with all cuts drained. Both engines
matched the render and ACK checks.

[Fixture and decoder](rdp.md#incremental-rsp-end-offers-under-scanout).
The exact ROM archive retains the loaded component pins, raw direct
boot and native packets, signed timing and byte comparisons, and
the complete default startup transcripts.

The full cold startup gate compared `3b57675` and `d5c9640`
in independent leases with matching hardware setup. All 872
outcomes matched by ID. The default ELFs match after normalizing
the displayed Git revision.

## Matched post-yield DPC wrap checkpoint

Two cold direct SummerCart64 NTSC boots of ROM
`41c3cd33c025a922812d03668680e7e64af96f7e1451a01f09f817459a0d2e18`
used an Expansion Pak, four neutral ports and libdragon
`e356bf3f56f7`. Each ran 20 arms with reciprocal visits. The
native pin is `72b89fab2784484eca2be9198b6dbe4222f4c237e0093684880a03948a7104ec`,
selecting ares `e5e1c3dd` and Mupen64Plus `07a2c10f`. Each
native run uses the exact standalone ROM and completes all
20 arms with matching depth, colors and guards. The upper
and successor list hashes are `0DB82815` and `586B9BC8`.
The guest submits the same writes in the same deadline
windows and observes two SP interrupts and their ACKs.

At the live wrap cut, both engines are tested against physical
START/END/CURRENT `024800/025E60/026140`, both valid bits set,
raw MI zero and SP_STATUS `343`. The accepted upper END
`0285A0` leaves 13,408 bytes unread, and 5,728 bytes are offered
to the lower range. Ares matches the cut in all four visits.
Six of the eight physical visits also match its entire raw
STATUS word `768`. The other two read `760`, with GCLK clear.
The full raw samples and exact-match counts are retained.

| Live wrapped milestone from release | N64 Count | Ares Count |
| --- | ---: | ---: |
| Pending bits clear | +1,235,502…+1,236,162 | +789,489…+789,764 |
| CURRENT enters lower successor | +1,235,502…+1,236,162 | +789,489…+789,764 |
| CURRENT reaches final END | +1,280,421…+1,281,089 | +822,129…+822,407 |
| Raw MI.DP asserts | +1,291,367…+1,291,842 | +830,192…+830,470 |
| Terminal CURRENT to raw MI.DP | +10,475…+11,215 | +7,791…+8,337 |

Ares differs first at the post-old-END STATUS sample
(`168` versus `1A8` on N64), then reaches the matched cut.
The first resolved timing difference from that cut is
successor admission, about 446,000 Count early. Terminal
CURRENT is also early in the matched live linear control.
The wrapped gap therefore survives with the same visible
starting backlog and is also present in contiguous work.

Mupen diverges by first yield, where CURRENT is `026A30`
against `026140` on hardware. It has already cleared the latches
by the live wrapped cut, so the decoder reports its staging
difference with no matched timing grade. Both selected engines
also lack the physical `F0` bytes of held prefetch at the frozen
cut. The held and empty-old controls retain those independent
results. The score uses the reciprocal hardware bracket
envelope and preserves the individual samples.

### Independent game and standalone holdouts

The archived q117 and q119 parked packets still show both valid
bits and upper CURRENT on hardware, with ares already in the
lower range. The matched standalone cut measures the service gap
that those unmatched initial states could not isolate.

The q1036 receive-only packet retains the three-field interval
and a 1,006,303-Count graphics receive. The combined RSP and
renderer trial reaches within 1,376 unread bytes of the full
hardware probe at final SP and still posts kernel DP 534,485
Count earlier relative to final SP. The exact
[long post-SP tail](#long-mapped-rdp-tail-after-final-sp) supplies
the independent large-backlog test with true RSP offers,
terminal CURRENT and raw DP. The one-slot VI mailbox fixture
separately covers the resulting post deadline.

The archived q1701 width-one timing trial replays both packets
byte for byte. Its 16 priced uploads leave the 690-Count
graphics receive and two-field result unchanged. The physical
receive is 505,917 Count over the three-field interval. The
[mapped pre-yield producer](#mapped-rdp-backlog-before-the-first-graphics-yield)
retains the separate SP and END checkpoints, and the paced
LoadBlock fixture retains the independent texture-service
measurements. The matched wrap fixture has no timed texture
uploads. These checks leave an unread-byte-only or texture-only
explanation insufficient for the observed deadlines.

Both complete default startup batches matched all 853 outcomes
by ID. The independent #1157 checker found the same documented
−808-byte opening in both. The exact standalone ROM, hardware
wire and native packets, full-suite captures, and the re-decoded
game holdouts are in
`Accu64Validation/runs/41c3cd33c025a922812d03668680e7e64af96f7e1451a01f09f817459a0d2e18/`.
[Fixture and decoder](rdp.md#matched-post-yield-dpc-wrap-checkpoint)

## Shade and texture across a pending RDP wrap

The version 2 ROM
`8e237987086ee69f4941f98c81a7ae1c40eb22b9cb2e4b57eba1ff6ea4287d43`
was built at `b2ab426` with libdragon `e356bf3f56f7`. Two NTSC
SummerCart64 direct cold boots used an Expansion Pak, four neutral
controllers and 5.028–5.030 seconds off. Both completed all 144 arms.
The shade-and-texture pair uses one-cycle mode `005041C8` and both
encodings have the same final color and untouched depth at each width.
The color hashes are `7855927D` and `DC26BB87` for wide and half-width.
The original Z-writing `0F`, FillRect and inert controls also pass
their distinct surface, guard and ACK checks.

Each pair starts at the observed 238→240 halfline transition in
progressive 320-wide RGBA16 AA0. Only H_START differs. All drawn wraps
retain START_VALID and END_VALID with raw MI.DP clear at the post-offer
cut. The wide `0E` starts that cut with 3,944 bytes unread in both
modes, and the half-width arm samples 3,784 blank and 3,944 visible.
Across both boots, the `0E` successor END write is bracketed at
+3,075…+3,081 Count relative to the beam anchor.

| Wrapped recipe, visible minus blank | Successor CURRENT | Terminal CURRENT | Raw MI.DP | Terminal-to-DP tail |
| --- | ---: | ---: | ---: | ---: |
| Wide `0E` | +12,691…+13,642 | +24,979…+25,933 | +25,758…+26,953 | +120…+1,930 |
| Half-width `0E` | +5,526…+9,548 | +10,643…+18,249 | +11,162…+19,017 | −135…+1,419 |
| Wide matched `0F`, Z disabled | +11,677…+13,134 | +24,740…+25,929 | +25,764…+26,951 | +123…+1,928 |
| Half-width matched `0F`, Z disabled | +4,520…+9,034 | +9,626…+18,251 | +10,151…+18,763 | −137…+1,414 |
| Wide FillRect | +7,573…+8,265 | +14,741…+15,693 | +15,002…+15,941 | −398…+908 |
| Half-width FillRect | +2,441…+4,940 | +5,524…+9,802 | +5,527…+10,058 | −643…+1,153 |

For wide wrapped `0E`, terminal CURRENT is +148,218…+148,804 Count
from the first END when blank and +173,532…+174,151 visible. The
separate tail is +5,818…+6,723 and +6,841…+7,748 Count. The wide
`0E`-minus-`0F` successor interval is positive in both apertures,
while the terminal contrast includes zero. Both encodings have a
larger scanout penalty at the wider geometry. The decoder retains
all per-visit brackets including the wider spread in linear and
half-width arms.

Both pinned native builds under lock `99bc6cf13fac` complete every
trial and match the physical color and depth hashes. Ares identity
`d8fd64327938` has both valid bits and the same wide `0E` unread
bytes, but wide terminal CURRENT arrives at +142,566…+142,918
Count across both settings. The signed wide `0E` wrap terminal
contrast is −352…+329. Mupen identity `d254ddbdffde` has no pending
bits after the offer in the drawn wraps. Its wide terminal and raw DP
share a sampled aperture and show −290…+264 Count visible minus blank.
These timings and the SM64 census use distinct command lists.

[Fixture and decoder](rdp.md#vi-scanout-across-a-pending-rdp-wrap).
The validation archive under the ROM hash includes the raw SC64 and
native packets, per-visit beam, write and event brackets, adjacent
version 1 compatibility evidence, and native component pins.

The full default startup comparison used `55a1c81` and `b2ab426`
on independent cold boots with identical hardware setup. All 872
outcomes match by ID. Both transcripts have 373 exact matches, 145
timings in range, 284 observations, 69 documented skips and one
expected BREAK.

## VI scanout across a pending RDP wrap

The standalone ROM
`350be7a4a4b6ec02c18775dbcbd584ea9ed590c35b2a07778b92fcfd1fb05f47`
uses the pinned libdragon `e356bf3f56f7`. Two independent direct
SummerCart64 NTSC boots with an Expansion Pak and four neutral
controllers each completed 48 trials, with four visits alternating
the order. Both visibility arms started on the same measured
half-line 240 transition. The wrap draw pairs' actual successor
END brackets put visible-minus-blank offer jitter within −30…+29
Count across the boots. Every wrapped draw has 3,944 upper bytes
unread at the post-offer sample, CURRENT `0281E0`, START/END
`026800/027928` and STATUS `760`. Raw MI.DP is clear there.
All trials preserve their guards, expected pixels, and raw DP/ACK.

| Draw-wrap milestone, Count | Blank N64 | Visible N64 | Paired visible minus blank |
| --- | ---: | ---: | ---: |
| Successor CURRENT | 166,395…166,983 | 189,659…190,275 | +22,678…+23,625 |
| Terminal CURRENT | 339,452…340,041 | 387,547…388,171 | +47,511…+48,719 |
| Raw MI.DP | 353,533…354,372 | 403,675…404,547 | +49,304…+50,775 |
| Terminal CURRENT to raw MI.DP | 13,752…14,660 | 15,797…16,709 | +1,144…+2,955 |

The CPU observes pending-clear and first successor CURRENT in
the same aperture in most visits. One blank trial samples the
latches clear while CURRENT still equals the old END, one poll
before the first lower CURRENT sample. The two inert controls
have signed terminal and DP envelopes that include zero. The visible linear draw control has
six pairs around +48k Count at terminal and one pair on each boot
around +116k. In the slower pair terminal CURRENT crosses into
vertical blank. The decoder keeps both groups and the measured
beam and offer brackets.

The exact ROM completes every trial on the ares and Mupen64Plus
components pinned by lock
`72b89fab2784484eca2be9198b6dbe4222f4c237e0093684880a03948a7104ec`.
Both match the N64 draw color and Z hashes `562ABE0D/BCFD16A5`
and the functional controls. Ares matches all eight wrapped
ownership checks and the 3,944-byte unread distance. The GCLK bit
differs at the post-END sample (`768` versus `760`). The first
resolved signed timing miss is pending-clear and successor CURRENT,
with −351…+342 Count across the ares pairs. Mupen has already
drained the upper range at the pre-offer sample and has neither
pending bit after the lower END. Its terminal and raw DP share the
first sampled aperture, and visible-minus-blank is −293…+285
Count for both. Both engines miss the draw timing comparisons.
The SM64 replay supplied workload context. The Accu64 lists,
textures and clear surfaces are independently authored.

Both full default startup batches agree on all 853 outcomes.
The independent strict #1157 checker reports the same
−808-byte opening on both. The exact ROM, raw N64 and native
packets, decoded trials, reference lock and complete startup
comparisons are in
`Accu64Validation/runs/350be7a4a4b6ec02c18775dbcbd584ea9ed590c35b2a07778b92fcfd1fb05f47/`.
[Fixture and decoder](rdp.md#vi-scanout-across-a-pending-rdp-wrap)

## Live RSP cursors during wrapping IMEM DMA

Two direct SummerCart64 NTSC cold boots of ROM
`edb49846e8893030b014d4b11d74f0954078ebcad8a312bb2a84831499d40000`
used libdragon `e356bf3f56f7`, an Expansion Pak and four neutral
controllers. Four reciprocal visits per boot exercised one and
256 incoming rows at the same source `0276A8` and local `1658`.
Each row is 4,096 bytes, separated by a 4,088-byte source skip.
All arms reached BREAK at `604`. CPU and RSP agree on final
MEM `1658` and DRAM `0286A8` or `225EB0`. All guard checks
and the complete final IMEM image pass independently.

Every physical live bracket is coherent. The one-row arm has
9–13 BUSY samples. All 176 samples are BUSY in each 256-row arm,
which reaches row 21 with 86,528–88,576 payload bytes observed.
There are 32–40 stable, progressed brackets per wrapped run.
At callback return, the wrapped arm still has SP DMA BUSY.

| Release to SP callback | N64 Count | Pinned ares Count | Pinned Mupen Count |
| --- | ---: | ---: | ---: |
| One row | 3,132…3,749 | 2,779…3,418 | 280…965 |
| Wrapped 256 rows | 10,499…11,510 | 12,643…13,118 | 117…570 |
| Wrapped minus one, paired | +7,118…+8,116 | +9,545…+10,027 | −456…+1 |

Both engines use the same Accu64 ROM. The earlier selection is pinned
by lock `72b89fab2784484eca2be9198b6dbe4222f4c237e0093684880a03948a7104ec`.
It preserves final data and guards. Pinned Mupen exposes zero BUSY
samples in either arm. Pinned ares reports 148 off-grid brackets
in each wrapped run. The promoted ares projection, pinned by
`aca4e6835e0dbbbc1dc7ccc2d1ec5f37b935ff17a5612c3a795fe52760d8baa5`,
clears those wrapped cursor errors. Only sampled address words
differ in the two ares packets. The wrapped callback remains
+1,133…+2,619 Count late relative to the physical envelope.
Both ares builds expose BUSY with a stationary submitted
address in the one-row control.

The fixed loop and RAM placement are original Accu64 code and
data. Timing is qualified on this ROM. The earlier physical
comparison used a different loop and supplied the test motivation.

The initial main startup batch saw the documented #558 transient
with a port-2 no-response on the last four-port reset trial.
The unchanged main ROM passed #558 on a new cold boot and
matched all 853 outcomes from the candidate. The strict #1157
checker found the known −808-byte opening on the repeat main
boot and passed on the candidate. All three runs are retained.
The exact ROM, both physical USB wires, pinned and projected
native packets and signed comparisons are in
`Accu64Validation/runs/edb49846e8893030b014d4b11d74f0954078ebcad8a312bb2a84831499d40000/`.
[Fixture and decoder](rsp.md#live-rsp-cursors-during-wrapping-imem-dma)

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
[Fixture and decoder](boot.md#cold-boot-phase-and-drift)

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
[Fixture and decoder](boot.md#cold-vi-mailbox-and-first-joybus-reads)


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
[Fixture and decoder](boot.md#timing-from-the-relay-command-through-ipl3)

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
[Count test in the suite](boot.md#cp0-count-writes-and-deadlines)


## Paced LoadBlock and PipeSync

The standalone ROM
`226a3f8182d741d39a2d2f0b95038bea09005b64f765f9906357d02d66bff758`
uses libdragon `e356bf3f56f7`. It was measured on an NTSC N64
with Expansion Pak, four neutral controllers and direct
SummerCart64 boot. Each boot exercised all 32 arms in reciprocal
order. The timed ranges contain no draw and no FullSync. A delayed
END appends one FullSync after the fetch measurement. Every arm
checked raw DP, ACK, the tagged COPY rows and source/frame guards.

Both independent cold boots passed all 32 arms. The table reports
16 loads minus one for the cut scheduled 128 Count after final data
END. The terminal CURRENT interval is independently bracketed.

| Transfer | Slot after load | Extra unread bytes | Extra END-to-CURRENT Count |
| --- | --- | ---: | ---: |
| 2,048 bytes, DXT 256 | NOP | +1,920…+2,064 | +4,810…+5,303 |
| 2,048 bytes, DXT 256 | PipeSync | +2,064 | +5,307…+5,939 |
| 3,200 bytes, DXT 103 | NOP | +2,544…+2,624 | +10,315…+10,937 |
| 3,200 bytes, DXT 103 | PipeSync | +2,544…+2,784 | +10,696…+11,310 |

At 2,048 bytes, substituting PipeSync for NOP in the repeated arm
moved terminal CURRENT by +316…+1,075 Count. At 3,200 bytes the
same contrast spanned −53…+902. The delayed FullSync's separate
END-to-raw-DP brackets spanned −3…+164 Count. Both edges usually
fall in the same poll aperture. The timing check scores the
repeated-minus-single fetch contrasts, including the three later
cursor cuts. The second boot also passes the first boot's ranges.

Pinned Mupen64Plus `4ed92d59` and ares `7e095cd1` pass all
structural and data checks on the same ROM. Both have zero unread
bytes at every post-final cut in all arms, with no resolved
repeated-upload delay. Each fails all 80 fetch contrast checks.

The motivating direct-SC64 observation is wire q114 (recorder tag
115), with 5,832 unread bytes at the cutoff. The captured suffix
contains LoadBlock, PipeSync and textured triangles, with no
FullSync. The preceding legacy q113 sample has a separate wire
label. This fixture uses private patterned texture data and a fixed
CPU END schedule, with measured timing from its own console runs.
The original #1135 and #1157 draw and NOP controls remain independent.

The complete default batches from pre-change `fab7d81` and the
candidate matched all 853 outcomes by ID, including #1135 and
#1157. The separate strict #1157 decoder measured the known
−808-byte opening against the −800-byte limit on both ROMs.
The bound is unchanged. Raw wire captures, exact ROMs, pinned
native packets and the full-suite comparison are preserved in
`Accu64Validation/runs/226a3f8182d741d39a2d2f0b95038bea09005b64f765f9906357d02d66bff758/`.

[Fixture and decoder](rdp.md#paced-loadblock-and-pipesync)

### Two-upload END spacing

Two independent direct SummerCart64 NTSC boots of ROM
`4926f9b3d648a3831dc441424e0a669c36e27f7ec6598fd724c7bb2039fc218f`
with libdragon `e356bf3f56f7` passed all 32 arms each. Both verified
the tagged COPY rows, unchanged source, framebuffer guards,
delayed FullSync and raw MI.DP ACK. The real END write brackets
spanned 374–392 Count apart in the short-gap arms and
1,015–1,033 Count apart in the long-gap arms.

| Scheduled gap | Slot after first load | Extra unread bytes before second END | Two uploads minus one, second END to terminal CURRENT |
| --- | --- | ---: | ---: |
| 384 Count | NOP | +16 | +73…+564 Count |
| 384 Count | PipeSync | +16 | +67…+568 Count |
| 1,024 Count | NOP | 0 | −309…+196 Count |
| 1,024 Count | PipeSync | 0 | −311…+191 Count |

Before the short-gap second offer, the two-upload STATUS was
`170` or `178` and the TMEM counter had advanced by 277–307 ticks
since the pre-first sample. At the long gap the first group had
reached END, STATUS was `0A8` and TMEM had advanced by 814–864.
The first-load-NOP controls read `0A8` and zero TMEM advancement.
PipeSync minus NOP for terminal CURRENT in the two-upload arms
spanned −305…+311 Count at the short gap and −311…+218 at the
long gap. These brackets leave a separate PipeSync timing cost
unresolved. The nominal +384 post-second cut sometimes ended as
late as +525 Count relative to the write. It retains its actual
aperture and is outside the paired timing score.

Pinned Mupen64Plus `4ed92d59` and ares `7e095cd1` passed all
32 functional arms. Both had zero unread bytes before the second
END, failing eight short-gap cursor checks each. The 17-offer
guest's rebuilt loadable segments match its qualified binary.

The full default batches from `d34f715` and the candidate matched
all 853 outcomes by ID. In the pre-change run, #1157's last
visible draw read straddled −1,648 and −1,488 bytes, with the
second read outside the independent host check's band. Both reads
were −1,648 in the candidate, which passed the strict host check.
The default ROM's loadable bytes differ only in the displayed
revision. #1157's bounds are unchanged.

Archived ROMs, packets and signed brackets are in
`Accu64Validation/runs/4926f9b3d648a3831dc441424e0a669c36e27f7ec6598fd724c7bb2039fc218f/`.
[Fixture and decoder](rdp.md#two-upload-end-spacing)

### Two-upload transfer size

Two direct SummerCart64 NTSC cold boots of
`fe021693e51600ed3350f7ac957525ae4efa6a263714190d918ede6ab9b1c942` ran
160 arms each with Expansion Pak, four neutral controllers and
libdragon `e356bf3f56f7`. Each boot checked the actual source and
LoadBlock words, reciprocal END order, timed pre-second CURRENT,
raw MI, terminal CURRENT, delayed FullSync and ACK, tagged COPY
rows and source/frame guards. Each boot's pre-second samples also
pass the other boot's observed ranges.

The table combines the two repeated-upload arms with and without
PipeSync at the measured aligned and shifted source addresses.
Count brackets are relative to the actual first data END write.

| First LoadBlock bytes / DXT | Scheduled gap | Pre-second Count | Unread bytes | STATUS / TMEM_BUSY | TMEM count increase |
| --- | ---: | ---: | ---: | --- | ---: |
| 2,048 / `0x100` | 384 | +263…+326 | 16 | `170`, `178` / 1 | 263…308 |
| 2,048 / `0x100` | 1,024 | +904…+965 | 0 | `0A8` / 0 | 814…888 |
| 3,200 / `0x067` | 384 | +263…+327 | 16 | `170` / 1 | 275…309 |
| 3,200 / `0x067` | 1,024 | +874…+969 | 16 | `170`, `178` / 1 | 1,092…1,173 |

Both sizes leave 16 bytes unread at the short gap. At the long
gap only the 3,200-byte loads remain pending, at both tested
placements. The long-gap aligned 3,200-minus-2,048-byte TMEM
count difference is +278…+346. All first-load-NOP arms
have zero unread bytes and zero TMEM advancement. Raw MI.DP
stays clear in every pre-second aperture and through data
retirement. The separately appended FullSync raises raw DP
at -3…+182 Count relative to its END.

The two boots recorded six and seven post-final cuts that opened
+134…+364 Count after their nominal cuts. Their raw apertures,
cursor, status and IRQ checks are retained independently of the
pre-second timing score.

With the same ROM, pinned Mupen64Plus `a87f5782` and ares
`e747e7d4` pass the data, guards and interrupt sequence on all
160 arms. Both report no unread bytes, TMEM_BUSY clear and zero
TMEM count advancement in every pre-second sample. The report
retains each failed pre-second check and the late-aperture flags.

The complete default startup batches from `999c982`
and the candidate match all 853 outcomes by ID. The candidate's
separate #1157 strict check records the known −808-byte opening.
An earlier cold baseline reproduced that result with the same
loadable image apart from the displayed revision. Its raw capture
is included, and the #1157 timing limits remain in effect.
The previous 17-offer, aligned two-upload and STATUS-only controls
retain identical loadable segments. The landing build of the size
fixture also matches the qualified ROM's loadable segments. The exact
ROM, both raw hardware packets, pinned native packets and suite
transcripts are in
`Accu64Validation/runs/fe021693e51600ed3350f7ac957525ae4efa6a263714190d918ede6ab9b1c942/`.
[Fixture and decoder](rdp.md#transfer-size-before-the-second-end)

## Two-upload status and counter transitions

The two-upload command bytes, physical buffers, END deadlines and
tagged COPY controls match the qualified fixture above. Each cold
status cartridge changes one selector word in the loadable image.
The first STATUS-only cartridge, for +224 Count, is
`b09dd09c5f48a76c32d3faebaf2e5ba81de95d542c0a57a61b0e47cc78d99411`.
One full cold series covers 22 combinations of offset and observer
mode. A second series repeats 11 selected cuts. Both include a
separate cold boot of the original `4926f9b3` joint observer. All trials use direct NTSC
SummerCart64, an Expansion Pak, four neutral controllers, at least
five seconds off and libdragon `e356bf3f56f7`.

All 1,056 isolated trials passed the END schedule, tagged COPY,
source and framebuffer guards, delayed FullSync and raw MI.DP ACK
checks. Both 32-arm joint control packets pass the existing cursor
and timing reference. Their repeated short-gap pre-second STATUS
distribution is `170` (16).

### Before the second END

| Cut | END-relative Count | STATUS | Unread |
| --- | ---: | --- | ---: |
| +224 STATUS only | +221…+236 | `170` (8/8) | — |
| +272 STATUS only | +269…+284 | `170` (8/8) | — |
| +272 STATUS first | +269…+314 | `170` (8/8) | 16 |
| +272 CURRENT first | +270…+316 | `178` (8/8) | 16 |
| +320 STATUS only | +317…+332 | `170` (8/8) | — |

The table uses the repeated short-gap NOP arm. Both multi-read
orders see raw MI.DP clear and 16 bytes unread. The STATUS-only
grid finds TMEM_BUSY set by the earliest sampled aperture. The
reciprocal read orders show a GCLK difference with overlapping
Count brackets and the same fetch/IRQ state. The counter-only
arm at +269…+295 Count shows a TMEM increment of 272 from the
pre-START read. The first-load-NOP control shows zero. Raw DPC_CLOCK and TMEM values are
retained independently of the sampled GCLK bit.

### After the second END

| Cut | END-relative Count | STATUS | Unread |
| --- | ---: | --- | ---: |
| +896 STATUS only | +893…+908 | `170` (8/8) | — |
| +896 STATUS first | +893…+938 | `178` (8/8) | 32 |
| +896 CURRENT first | +894…+939 | `170` (8/8) | 32 |
| +960 STATUS only | +956…+971 | `170` (4/4) | — |
| +992 STATUS only | +989…+1,005 | `0E8` (4/4) | — |
| +1,024 STATUS only | +1,022…+1,037 | `0A8` (8/8) | — |

In the repeated short-gap NOP arm, both +896 joint orders see
32 bytes unread and raw MI.DP clear. The STATUS-only sweep for
that arm first shows TMEM_BUSY clear at the +992 cut. With
PipeSync the +1,024 samples are `170` (6/8) and `1F8` (2/8) over
+1,022…+1,037 Count. The +896 counter-only increment is 1,516
with NOP and 1,468–1,470 with PipeSync. The later data-drained check and separate FullSync pass
in both cases.

All reported intervals are signed Count brackets from the actual
END write. The offset sweeps combine independent trials and preserve
mixed STATUS results. The counter reads run separately from STATUS
and CURRENT. The data show which levels were observed inside
each aperture and leaves the exact transition cycles open.

The detached retained Mupen pair (core `19bdea05`, renderer
`fa096934`) passes the schedule, data and IRQ checks in all 44
replays. The owner switch changes only the TMEM_BUSY bit in the
sampled STATUS words. At +270…+277 Count the repeated
short-gap STATUS-only cut is `168` without ownership and `178`
with it, while the console reads `170`. At +1,024 the trial
has cleared TMEM_BUSY in all arms. Both replays report zero
TMEM counter advancement in the +272 counter cut.

The default-suite ROMs match all 853 outcomes by ID against
`df2025b`. The candidate passes the independent strict #1157 check.
The baseline reproduces the known −808-byte opening and −1,488-byte
final visible cursor observations. The timing limits are unchanged.
The exact ROMs, USB packets, signed cut grid and detached build
identity are in
`Accu64Validation/runs/b09dd09c5f48a76c32d3faebaf2e5ba81de95d542c0a57a61b0e47cc78d99411/`.
[Fixture and decoder](rdp.md#tmem_busy-and-gclk-around-the-two-end-offers)

## Staged addresses on a drained RD_LEN reload

Two cold direct SummerCart64 NTSC boots of standalone ROM
`9ca8ef1b7d266756d2e7be5c7a4173bef26755bd68eb8f0320c18ad72eb8ca28`
with libdragon `e356bf3f56f7` passed all 32 arms. The original
16-byte read retired at MEM `390`, DRAM `021C58`. The replacement
pair was `5C0/021C88`, and the decoy was `900/021CC8`.
The address-only stage preserved the architectural readback.

| Reload address writes | Final MEM_ADDR | Final DRAM_ADDR |
| --- | ---: | ---: |
| Neither | `388` | `021C50` |
| MEM only | `5C8` | `021C50` |
| DRAM only | `388` | `021C90` |
| Both | `5C8` | `021C90` |

All four CPU/RSP initiator pairs produced those same endpoints.
Both LEN aliases ended at `FF8`. The second qword came from the
selected staged source with the new tags. Untouched DMEM, the
source, the RSP program, and raw MI.SP checks all passed.

Pinned ares `7e095cd1` matched both physical packets byte for byte.
Pinned Mupen64Plus `4ed92d59` completed all arms and selected the
wrong qword in 18 of 32. With neither address rewritten, CPU-issued
reloads used the advanced cursors, ending at `398/021C60`.
CPU→RSP used the intentionally distinct earlier RSP pair and
ended at `908/021CD0`. RSP→RSP and the reloads that wrote both
addresses transferred the expected payload. The independent
address-only readback check also distinguishes CPU writes which
change Mupen's reported cursor immediately.

Both default cold batches matched all 853 outcomes by ID. The
pre-change `33b2675` run reproduced the known #1157 opening
sample of −808 bytes. The candidate passed the separate strict
#1157 host check, and its default loadable segments differ
from the pre-change ROM only in the displayed revision.

The separate research fixture's N64 packet
`cf5df7cd51ee5fbf1c4253fe3a9e87e717807eaef0a1eeb3724c60d12b351e5e`
is retained as provenance. The Accu64 fixture has its own tags,
memory placement and reciprocal matrix. The exact ROMs, raw
SC64 frames, native packets and default-suite comparison are in
`Accu64Validation/runs/9ca8ef1b7d266756d2e7be5c7a4173bef26755bd68eb8f0320c18ad72eb8ca28/`.
[Fixture and decoder](rsp.md#staged-addresses-on-a-drained-rd_len-reload)

## Scalar RSP loads before IMEM DMA

Standalone ROM
`130fc356de6eb04a8f6c894d51053366641ff2857ebfeab29d882922b93c9400`
uses libdragon `e356bf3f56f7`. The console setup is a direct
SummerCart64 NTSC boot with an Expansion Pak and four neutral controllers.
The fixture offers one `F80`-byte row at local `1080`.
These are the results for the authored DMEM pattern.

| Scalar load | Saved word | Staged DRAM | Final DRAM |
| --- | ---: | ---: | ---: |
| LH at `032` | `FFFF83B4` | `02D000` | `02DF80` |
| LW at `032` | `83B42656` | `024000` | `024F80` |
| LW at `030` | `51C283B4` | `028000` | `028F80` |
| LW at `032`, supplied source | `83B42656` | `024000` | `024F80` |

Both independent cold boots passed all 24 arms. The final MEM and
two LEN aliases are `1000/FF8/FF8` in each arm. The CPU's late-only,
warmed sham and cursor-poll visits agree on those values, the
expected IMEM and DMEM, both bank guards, and raw MI.SP. The live
terminal STATUS is `040`, with MI.SP clear before and after the
subsequent RSP self-HALT.

Both boots saw BUSY in all eight polling visits. The first BUSY
sample apertures span +135…265 Count on cold A and +134…265 on
cold B. The first drained samples span +528…809 and +528…801,
respectively. The supplied-source minus derived-LW completion
brackets overlap zero in all four reciprocal pairs. The polled
register bundle takes +69…78 Count more than its warmed sham
on cold A and +69…77 on cold B. Timing is retained separately from
the functional results and depends on the observation aperture.

Three replays each on ares executable `1488bc69c437` and Mupen
core `8e78078066b8` under reference lock `f48b11acb7a1` match
the functional results and memory hashes. For unaligned LW, the
matched first-drained sample is −314…−132 Count in ares minus
hardware and −620…−438 in Mupen minus hardware. The ares visits
show BUSY. The Mupen visits already show the drained tuple at the
first sample. These are signed observation intervals with the
same polling schedule.

The two default cold runs on baseline `7b72003` and candidate
`8c56682` matched all 873 outcomes by ID. Their loadable payloads
differ only in the displayed revision. The exact ROMs, raw SC64
frames, reference identities, and per-visit signed comparisons
are in
`Accu64Validation/runs/130fc356de6eb04a8f6c894d51053366641ff2857ebfeab29d882922b93c9400/`.

[Fixture and decoder](rsp.md#scalar-lh-and-lw-before-an-imem-read)

## Late FullSync after an acknowledged list

Two cold direct SummerCart64 NTSC boots of standalone ROM
`518b92d10bb14b9115e0f3e6770e19c1d0bb52c155b69b7141250142e66e3532`
with libdragon `e356bf3f56f7` passed all 16 arms. The two lists
contain 9 and 414 qwords, respectively. Each pair's final qword
changes FullSync to TileSync by toggling one opcode bit.
Both versions reached the same terminal CURRENT. Every TileSync
arm retained raw MI.DP clear across 3,750,000 Count (80 ms).
Settled STATUS was `080` for FullSync and `0A8` for TileSync.
SP remained halted, and the recovery IRQ, ACK and data checks passed.

| List | N64 END → terminal CURRENT | N64 END → raw MI.DP | Mupen64Plus END → raw MI.DP | ares END → raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Short | −25…+276 | +53…+793 | −2…+92 | +27…+759 |
| Mixed | +20,145…+20,500 | +21,245…+21,585 | +722…+904 | +6,165…+6,404 |

All values are Count brackets from the measured FullSync arms.
The second boot's IRQ brackets overlap the first boot's ranges
for both profiles. In the mixed pair, the early N64 CURRENT was
16–24 bytes past START with STATUS `1E8`. Mupen and ares had read
960 and 240 bytes respectively, both at `168`. On the console,
raw MI.DP followed terminal CURRENT by +780…+1,341 Count. The
mixed TileSync reached END in +20,329…+20,566 Count.

Pinned Mupen bundle `79439f6b` and ares executable `7e095cd1`
passed all functional arms. The signed mixed-list END-to-IRQ
deviations from the console ranges were −20,863…−20,341 Count
for Mupen and −15,420…−14,841 for ares. The short-list envelopes
overlap, although three individual Mupen brackets fall before
the hardware range. The complete apertures, including negative
lower bounds due to sampling, are retained.

All 853 default outcomes matched by ID against `b877464`.
The candidate's strict #1157 checker recorded the known
−808-byte opening sample. The archived `33b2675` pre-change
boot recorded the same cursor difference and the same active
and idle Count brackets. Its default ROM, current main, and
the candidate have identical loadable bytes apart from the
displayed revision. The #1157 bound is unchanged.

The separate parked SM64 comparison motivates the fixture. It
observes a supplied range after a previous ACK. The live accepted
range remains unobserved. Accu64 supplies private texture and
framebuffer data and measures its own command lists. Raw captures,
native packets and the default-suite comparison are in
`Accu64Validation/runs/518b92d10bb14b9115e0f3e6770e19c1d0bb52c155b69b7141250142e66e3532/`.
[Fixture and decoder](rdp.md#late-fullsync-after-an-acknowledged-list)

### Drained STATUS at the IRQ and after 80 ms

Version 2 ROM
`eaeb159a4e6b6b1b0363565a502aa72d6cd1666f51f7590f10c3ccc7641133f8`
keeps both original authored lists and holds off ACK until
80 ms after END. Two direct SummerCart64 cold boots passed all
16 arms each. Both profiles reported STATUS `080` at the
FullSync IRQ and at 80 ms. Both TileSync controls reached END,
reported `0A8` at 80 ms and kept MI.DP clear. The checker
scores these STATUS observations separately from the functional
checks and the IRQ timing. An offline change to `0E0` in
both FullSync snapshots failed only the STATUS checks.

| Profile | N64 END → terminal CURRENT | N64 END → raw MI.DP | Mupen END → raw MI.DP | ares END → raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Short | −25…+279 | +53…+791 | −2…+92 | +27…+759 |
| Mixed | +20,228…+20,623 | +21,354…+21,601 | +718…+898 | +6,165…+6,421 |

Both native builds pass the authored STATUS and data checks.
Mixed raw MI.DP was 20,456–20,883 Count early in Mupen
`a87f5782` and 14,933–15,436 early in ares `e747e7d4`.
The second console boot passes the first boot's timing ranges.
Version 1 packets and the original timing reference remain
supported.

The independently supplied parked range has a different STATUS
result on the same ares build. It reaches CURRENT `001688` and
asserts raw MI.DP at +5,201…+5,473 Count with STATUS `0E0`,
which persists at 80 ms. The N64 and promoted Mupen report
`080` at both samples. Their parked IRQ brackets are
+35,149…+35,418 and +29,501…+29,762 Count respectively.
All three parked TileSync runs finish at CURRENT `001688`,
STATUS `0A8` with raw MI.DP clear. The archive preserves the four
parked receipts separately from the version 2 packets.

All 853 default outcomes matched by ID against `d2fa27f`.
The separate strict #1157 checker reproduced the known
−808-byte opening sample on both ROMs. Both captures and
their signed timing apertures are in the same archive.

`Accu64Validation/runs/eaeb159a4e6b6b1b0363565a502aa72d6cd1666f51f7590f10c3ccc7641133f8/`

## I4 FillRect and vertical scissor bounds

Two reciprocal passes used one direct SummerCart64 NTSC cold boot
per variant, the same Expansion Pak and four neutral controllers.
Each cartridge used libdragon `e356bf3f56f7` and differed from the
inverted-bound cartridge in one selector byte in the loadable ELF.
Its ROM SHA-256 is
`69d57dc07c9126bee4fab6e862825ffce2100abe45b52de35368baffa764c0e9`.
The generated 64-byte target range has its own color and depth
buffers. A legal primer raised MI.DP and was acknowledged before
each target. The target IRQ, if any, stayed pending for the full
80 ms window before ACK and submission of the successor marker.

| Target | Raw scissor Y (10.2) | Raw MI.DP | STATUS at first IRQ / 80 ms | Successor marker and fresh MI.DP |
| --- | ---: | --- | --- | --- |
| I4 inverted | 20 → 8 | Yes | `080` / `080` | Yes |
| I4 one-quarter-pixel inverted | 20 → 19 | Yes | `080` / `080` | Yes |
| I4 equal | 20 → 20 | Yes | `080` / `080` | Yes |
| I4 covered, Z compare and image read | 20 → 36 | Clear through 80 ms | — / `0E0` | Outside the stalled arm |
| RGBA16 covered | 20 → 36 | Yes | `080` / `080` | Yes |
| I4 covered, image read only | 20 → 36 | Clear through 80 ms | — / `0E0` | Outside the stalled arm |

All targets reached terminal CURRENT at START +64. For the
completing targets, END-to-raw-DP observation brackets across the
two passes span +2…+246 CPU Count. These brackets include the
polling aperture and are recorded as telemetry. Only the RGBA16 target changed color: 80 pixels in
the expected interior. The depth surface was unchanged in every arm.
All framebuffer and depth guards were intact.

On the same cartridges, selected ares `e747e7d4` raised the
target IRQ at STATUS `0A0` for all five I4 variants. None reached
the successor marker and IRQ. The detached guard trial
`c8b68547` changes the inverted and one-quarter-pixel inverted
variants to `080` with both correct IRQs and markers. It leaves the
equal-bound and covered I4 results at `0A0`. Selected Mupen
`a87f5782` raised the target IRQ at `080` on all five I4 variants
and failed to draw or interrupt on their successors. Both selected
engines passed the legal RGBA16 control. The independent parked
mixed list reported `0E0` on selected ares. Its validation trace
motivated the matrix and is preserved separately.

All 853 default outcomes match by ID against `2a1dc99`. Both
default-suite captures passed the separate strict #1157 check.
The exact ROMs, loadable layout check, both cold passes, native
packets, detached build identity and default-suite captures are in
`Accu64Validation/runs/69d57dc07c9126bee4fab6e862825ffce2100abe45b52de35368baffa764c0e9/`.
[Fixture and decoder](rdp.md#i4-fillrect-and-vertical-scissor-bounds)

### I4 FillRect horizontal clip and single row

Six independent cold direct SummerCart64 NTSC boots repeat the
three I4 FILL image-read (`0x40`) variants in reciprocal order.
The carts use the same rectangle, command buffers, guards and
80 ms hold. Their loadable images differ only in the selector.
The extension leaves all six earlier loadable images unchanged.
The X-clipped ROM SHA-256 is
`d43f85ab68a656db845c82307b15f8db5ab1a79b39756cc1412efe9e8b8c7c19`.

| Variant | Authored scissor | Settled STATUS | Target raw MI.DP | Successor |
| --- | --- | ---: | --- | --- |
| `coverage-ordered` | `ED010014 000F0024` | `0E0` | Clear through 80 ms | No offer after the stall |
| `coverage-x-empty` | `ED070014 000F0024` | `080` | Yes | Marker and fresh MI.DP |
| `coverage-one-row` | `ED010014 000F0018` | `0A0` | Clear through 80 ms | No offer after the stall |

All arms reached END at `0228C0`. The X-clipped target and
successor raise MI.DP within +2…+246 and
+2…+244 Count of their respective END writes.
The one-row stall keeps PIPE_BUSY set and CMD_BUSY clear at
80 ms. The ordered four-row stall keeps both busy bits set.

The target, depth and guards retain their seeded FNV-1a hashes
`7574AC8D`, `3D210095` and
`1E7301E5` through both snapshots in every arm.
The successor hash starts at `C2A17771` and
changes to `C484A7FA` only in the X-clipped arm. Its four
expected pixels and all guards pass.

The exact detached ares executable `283e46f6` matches the
ordered control. In the one-row arm it suppresses native's early
IRQ but holds STATUS `0E0` instead of the physical `0A0`.
The X-clipped packet is byte-identical to selected ares
`e747e7d4`. It raises the target IRQ at `0A0` and misses the
successor marker and IRQ.

Pinned Mupen64Plus `a87f5782` reaches END at STATUS `080` and
raises raw target MI.DP on all three coverage variants. In the
X-clipped arm, the successor is offered after ACK. All four marker
pixels remain at their seed values and raw successor MI.DP stays
clear. The ordered and one-row arms both fail the separate
target IRQ assertion. The current checker accepts all 18 archived
physical packets and the native RGBA16 control. All six original
native packet hashes reproduce. The replay records are in
`Accu64Validation/runs/d43f85ab68a656db845c82307b15f8db5ab1a79b39756cc1412efe9e8b8c7c19-mupen-a87f5782/`.

All 853 default outcomes match by ID against `1320e0c`.
The separate #1157 checker again sees the documented −808-byte
opening in both the candidate and the exact pre-change cold
repeat. Its score and bounds are unchanged.
Exact ROMs, USB captures, reference hashes and native receipts
are in
`Accu64Validation/runs/d43f85ab68a656db845c82307b15f8db5ab1a79b39756cc1412efe9e8b8c7c19/`.
[Fixture and decoder](rdp.md#horizontal-clipping-and-one-covered-row)

### I4 FillRect two-row width controls

Seven direct SummerCart64 NTSC cold boots cover the two new variants
and same-build controls. The two widths each run twice, in reciprocal
order. The carts use libdragon `e356bf3f56f7`, an Expansion Pak and
four neutral controllers. They share one loadable image apart from
the variant selector. The 2 × 20 ROM SHA-256 is
`ef312527ed6bd2030539c2d63439d9a539d4ff7ed93f56e7a584fe2c4985df6c`.

| Shape | Scissor words | Cold boots | Opening STATUS/MI | 80 ms STATUS/MI | Fresh target MI.DP | Successor |
| --- | --- | ---: | ---: | ---: | --- | --- |
| X-empty | `ED070014 000F0024` | 1 | `0E8/00` | `080/20` | Raised | Marker and IRQ |
| 1 × 20 | `ED010014 000F0018` | 1 | `0E8/00` | `0A0/00` | Clear | Unsubmitted |
| 2 × 20 | `ED010014 000F001C` | 2 | `0E8/00` | `0A0/00` | Clear | Unsubmitted |
| 2 × 10 | `ED010014 0004801C` | 2 | `0E8/00` | `0A0/00` | Clear | Unsubmitted |
| 4 × 20 | `ED010014 000F0024` | 1 | `0E8/00` | `0E0/00` | Clear | Unsubmitted |

Every target reaches END at `0228C0`. Both two-row widths reproduce the one-row PIPE_BUSY-only stall.
The four-row, 20-pixel control also keeps CMD_BUSY set.
The sampled narrow and wide two-row cases share the same
settled state at covered areas of 20 and 40 pixels.

The target, depth and guard hashes remain at their seeded values
after the hold and after the successor stage. The X-empty control
paints its four expected successor pixels and raises a fresh second
MI.DP. The earlier nine packet references continue to pass.

All 853 default-suite outcomes match by ID against `2a1ef18`.
The archive retains the first candidate's documented #536 port-2
INFO response difference (`0x02`) and the matching cold repeat with
the exact same candidate ROM.
The separate #1157 host check records the known baseline
opening observation. Its score and bounds are unchanged.
The exact carts, raw status and MI observations, wire captures,
and verification are in
`Accu64Validation/runs/ef312527ed6bd2030539c2d63439d9a539d4ff7ed93f56e7a584fe2c4985df6c/`.
[Fixture and decoder](rdp.md#two-covered-rows)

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

[Fixture and decoder](boot.md#cold-dpc-start-without-end)

## Running SP interrupt and BREAK during queued DMA

Two independent cold direct SummerCart64 NTSC boots of the
standalone ROM
`388426aa67c69bda928d7d19ebf8eaf4c78f4a1815d5d48bd64867b0d72b67c3`
with libdragon `e356bf3f56f7` passed both arms. The fixture uses
private source arrays with the original 2 KiB address phase.
It does not depend on the original game's RDRAM addresses.

Both measured first IRQs retained BUSY/FULL, SIG1/SIG2 and
INTR_BREAK while HALT and BROKE were clear. STATUS remained
`4FCC` at first ACK. The CPU-owned marker changed from 1 to 0
after ACK and before the RSP release. The next sample was
`4FCF` with MI.SP and IP2 set on BREAK, or `4FCD` with both
clear on quiet HALT. The second ACK left both raw lines
clear. Both descriptors remained live through that sample.

| CPU Count bracket | BREAK arm | Quiet HALT |
| --- | ---: | ---: |
| Release to first raw IRQ | −26…+144 | +16…+56 |
| First ACK to owner clear | +4,185…+4,232 | +4,100…+4,107 |
| RSP release to terminal observation | −62…+243 | −4…+61 |
| Terminal observation to DMA drain | +119,010…+119,416 | +119,209…+119,353 |

The carryover at the terminal observation is an in-flight
cursor in the primary source, with the IMEM bank selected.
The two DRAM reads bracketed 41,912–42,168 primary payload
bytes in the BREAK arm and 38,832–39,088 in the quiet arm.
After drain, the local cursor was `F40`, DRAM was the secondary
source plus 64, and both LEN aliases were `FF8`. The 16 queued
words, both guards and resident instructions verified. The
signed intervals include the sampling aperture and are
retained separately from the structural pass conditions.

Pinned ares passed all groups on the exact ROM. Pinned
Mupen64Plus delivered and cleared both IRQs as expected and
passed the owner, opcode and payload checks. It reached
the queued transfer's terminal cursor before the first IRQ
sample, with STATUS `4FC0` at that sample. It failed the
separate DMA residency and cursor checks in both arms.

[Fixture and decoder](rsp.md#running-sp-interrupt-and-break-during-queued-dma)

### Two SP messages before owner clear

Two independent cold direct SummerCart64 NTSC boots passed all
three arms of `sp-queued-irq-deferred.z64`, using libdragon
`e356bf3f56f7`, an Expansion Pak and four neutral controllers.
The ROM SHA-256 is
`f4c36d5dd84e4c54884a8e3ede6791300d8dfbd2f246fecf34e98167f3b4a5ee`.

| Arm | First → terminal STATUS | Owner at the two pre-ACK samples | FIFO depth after each operation | Terminal ACK → owner clear |
| --- | --- | --- | --- | ---: |
| Interleaved BREAK | `4FCC → 4FCF` | 1, 0 | 1 → 0 → 1 → 0 | −1,245…−1,189 Count |
| Deferred BREAK | `4FCC → 4FCF` | 1, 1 | 1 → 2 → 1 → 0 | +398…+405 Count |
| Deferred quiet HALT | `4FCC → 4FCD` | 1, 1 | 1 → 0 | +423…+434 Count |

Both BREAK arms see MI.SP and Cause.IP2 high at each pre-ACK
sample and clear after each ACK. In deferred BREAK, the second
message has stored owner 1 when it reaches the consumer after
the first message cleared the live owner to 0. The quiet
terminal sample has MI.SP and IP2 clear and produces no second
message. Its terminal ACK is the same control write with the
line already clear.

BUSY/FULL stays set through the terminal samples and ACKs.
The deferred BREAK's terminal DRAM reads bracket 38,192–38,448
bytes of primary IMEM progress. The CPU drains its FIFO before
polling for DMA promotion and drain. All arms verify the
queued DMEM words, both guards, copied IMEM and terminal cursors.
The original two-arm loadable image and its packet checks
remain supported. The Count brackets include the sampling
aperture. The supplied game traces motivate the owner ordering
and are archived as separate receipts.

Pinned ares passes all groups. Pinned Mupen passes raw IRQ,
ACK, FIFO and owner order, HALT/BROKE and terminal payload.
It has already drained both requests at the first IRQ,
failing DMA residency independently.

All 853 default-suite results match by ID against `6eba3b5`.
The separate #1157 decoder reproduces the documented −808-byte
opening on both default ROMs. Its score and timing limits are
unchanged.

The raw console packets, exact ROMs, signed Count brackets and
pinned native packets are in
`Accu64Validation/runs/f4c36d5dd84e4c54884a8e3ede6791300d8dfbd2f246fecf34e98167f3b4a5ee/`.
[Fixture and decoder](rsp.md#deferred-consumer-ordering)

## Fixed-layout first-fetch phase sweep

Two cold direct SummerCart64 NTSC boots with libdragon
`e356bf3f56f7` passed all 304 trials on standalone ROM
`2dc791426764e235f8ed8637fb9c5b6844e65dedc1f259a4c6049ad536c3b942`.
Each boot traversed the phase sweep four times in reciprocal order.
The N64 had an Expansion Pak and each power-off interval exceeded 5 s.
Both runs used closed horizontal scanout at launch halfline 192.
The common producer call was at IMEM `F54`, and the RSP assembly
word fingerprint was `91D111B2`. An incoming read of `FFFFFFFE`
started at physical `04D690` and IMEM `1000` with 256 rows of
4096 bytes and effective source skip `FF8`.

| NOP delay | Adjacent slots `7FC/800` | Same-qword slots `7E8/7EC` |
| --- | --- | --- |
| 0, 48, 56 | Resident `10/40` | Resident `10/40` |
| 64, 72 | Copied `20/80` | Six copied and two resident per delay |
| 80 through 448 at sampled delays | Copied `20/80` | Copied `20/80` |

Both layouts returned the resident pair with DMA idle and the copied
pair after a full drain. In the active arms, the RSP and CPU samples
around the producer call and BREAK still showed BUSY set and FULL
clear. In the adjacent layout at 56 NOPs, the RSP's source cursor
represented 1,776–2,032 payload bytes before the call and 2,288–2,544
after it. The Count bracket from CPU release to BREAK was +337…+347.
At 64 NOPs the corresponding ranges were 2,160–2,416 and 2,544–2,800
bytes, with +381…+391 Count to BREAK. These are sampling apertures.
The packet retains both cursors and the CPU beam and Count readings
for each visit. Final IMEM, the terminal local and DRAM cursors and
RD_LEN matched across both boots.

Selected ares `214dd02e` missed 36 tagged-operand checks, with valid
in-flight cursors. At 64 NOPs in the adjacent layout it still sampled
the resident pair, with 768–896 payload bytes before the call. At
144 it reported the mixed `20/40` pair on the adjacent layout.
Selected Mupen64Plus `8c7e8fc7` returned the copied pair in every
active arm and had already drained DMA at both active observations.
Both emulators passed the resident, drained and terminal-data controls.

For comparison, the three archived physical runs of ROM
`a3a0e5c8d0d59764a43dff50822b2701f8834b7598cb3075dca29bc26befed4a`
all reported resident operands for ID 397's `680` and `700`
targets. The ares 60-clock trial on that image reported the copied
pair. The standalone ID 397 qualification observed both outcomes
at those targets and retains its original acceptance.

[Fixture and decoder](rsp.md#fixed-layout-first-fetch-phase-sweep)

## Self-overwriting IMEM wait loop

Two cold NTSC N64 boots used direct SummerCart64, an Expansion Pak,
four neutral controller ports and libdragon `e356bf3f56f7`. Relay-off
intervals were 5.027 and 5.021 seconds. Both used standalone ROM
`badeb3e5d0c8a766fd04ed291f11759e2a46bee7a5789170d8b41ba032bdda67`.
Each boot completed all 128 runs, including 16 endpoint controls.

The RSP offered `1A3D` / `058FFD` / `FFFFFFFE`. The effective
destination and source were `1A38` / `058FF8`, with 256 wrapping
4,096-byte rows and a 4,088-byte source skip. IMEM PC `240` was
rewritten from source-row offset `808`, at physical `059800` in
row zero. The DMA images preserve every other instruction.

The table gives first copied execution visit numbers and frequencies
across both boots. Visit 1 means the copied instruction executed on
the first call.

| Launch delay, NOPs | DPC idle | Mapped DPC fetch outstanding |
| ---: | --- | --- |
| 0 | 3 × 7, 4 × 1 | 3 × 8 |
| 24 | 2 × 5, 3 × 3 | 2 × 2, 3 × 6 |
| 48 | 2 × 8 | 2 × 6, 3 × 2 |
| 64 | 2 × 8 | 2 × 8 |
| 80 | 1 × 5, 2 × 3 | 1 × 2, 2 × 5, 3 × 1 |
| 96 | 1 × 6, 5 × 1, 6 × 1 | 1 × 8 |
| 112 and 128, each | 1 × 8 | 1 × 7, 2 × 1 |
| 160 through 448, each sampled delay | 1 × 8 | 1 × 8 |

Both RSP BUSY reads on each side of each retained execution were set
in every active case. In the mapped-list arms, the CPU observed
unread commands, DPC DMA_BUSY and raw DP clear before release and
after BREAK. After BREAK it still saw 320 unread bytes in all
112 active mapped-list runs. The no-DMA control returned resident
BUSY=0 on visit 1. The fully drained control returned the copied tag
on visit 1 with BUSY clear. Both controls passed on every visit.

In the active idle-DPC runs, release to SP occupied +362…+1,958 Count
across the sweep. The mapped runs occupied +384…+1,944, with raw DP
observed +605,227…+646,975 Count after SP. The aperture includes
the CPU observation cadence. The RSP samples carry an execution
ordinal and the joint local, source, RD_LEN and BUSY readings.
CPU Count brackets surround the RSP interval independently.
Terminal IMEM, both length aliases, final local and source cursors,
the RDP marker guards and both IRQ acknowledgements passed.

Selected ares `214dd02e` passed the checks and always saw the
copied word on visit 1 at 64 NOPs, where all 16 hardware runs
needed visit 2. Selected Mupen64Plus `8c7e8fc7` saw the copied word
on visit 1 in all active runs, with BUSY already clear at each
execution and raw DP already set before release in the mapped arm.
Its endpoint controls passed. No visit cutoff is graded. The
physical SM64 capture motivating this test shows an active transfer.
The exact instruction retired in the game remains unobserved.

The archive under `Accu64Validation/runs/badeb3e5d0c8a766fd04ed291f11759e2a46bee7a5789170d8b41ba032bdda67/`
contains both wire captures, both native packets, the ROM/ELF, and
per-phase signed Count envelopes for the same binary.

| Capture | Binary packet SHA-256 |
| --- | --- |
| N64 A | `e94babded80f82e961c9adcd270a00fd11fa93dd40a677cb88dd9be7a9d96b9e` |
| N64 B | `60e1c22aa390ebe493feeedbec21866e460212bffea86b884036cfb62fa602bf` |
| ares | `e3dbde73eb1675842cc69e24aea7c11a74518004b1149fa9f2d5207deff66082` |
| Mupen64Plus | `f2ae4178db66ff238eb07401ca4bff2f5de5cdb4bee878beb93e24ca9014a733` |

[Fixture and decoder](rsp.md#self-overwriting-imem-wait-loop)

## Four-port short Joybus replies

The authored standalone ROM SHA-256 is
`1027afaffcd1bad896dce08c68487141faf7069b0678025f0d58b5002a884a88`.
Four independent NTSC boots used direct SummerCart64 and an RX2
controller fixture with all four standard pads detected. The two
sequences used the same ROM, command list and literal reports. Each
started with a full seed and a shared P3-short exchange. The final
exchange shortened P1 through P3 and optionally P4. A separate
one-pad cold boot detected mask `01` and stopped after INFO.

The table gives conservative Count brackets from the RD64B write
to the target's first raw MI.SI. Deltas subtract interval endpoints.

| Capture | Three short | Four short | Four minus three |
| --- | ---: | ---: | ---: |
| N64 pair A | 63,624–63,674 | 66,166–66,215 | +2,492…+2,591 |
| N64 pair B | 63,631–63,680 | 66,143–66,194 | +2,463…+2,563 |
| Mupen64Plus, selected objects | 64,002–64,019 | 2,293–2,310 | −61,726…−61,692 |
| ares, selected objects with host width admission | 63,988–64,045 | 56,383–56,440 | −7,662…−7,548 |

Against the union of both hardware boots for each arm, the signed
MI.SI errors for Mupen are +322…+395 and −63,922…−63,833 Count.
For ares they are +308…+421 and −9,832…−9,703. The target BUSY
clear is retained independently. Its hardware envelopes were
63,624–63,680 and 66,166–66,225 Count, respectively.

The four-port replays all matched the complete PIF packets.
The first three ports retained fourth bytes `31/42/43`. In the
matched full-P4 arm, P4 received `D4` with flag `04`. In the
four-short arm, P4 retained `64` with flag `44`. The guarded RDRAM
buffers and SI acknowledgements passed. The board's width counters
and literal report receipts were verified separately from the
guest readback. The native manifests are `65cc6ff2` (Mupen64Plus)
and `07cf6be8` (ares). The ares four-short replay changes only
host admission of the width schedule.

The external same-ROM fixture measured 64,398–64,434 Count with
three short replies and 66,973–67,009 with four, for +2,539…+2,611.
An additional published four-short packet measured 67,039–67,075.
Those packets use a different input tape and timing observer.
Their native four-short brackets were 2,288–2,307 for Mupen
and 56,393–56,433 for ares. The tests observe SI and PIF directly.
Stock audio and graphics scheduling remains unobserved here.

The archive under
`Accu64Validation/runs/1027afaffcd1bad896dce08c68487141faf7069b0678025f0d58b5002a884a88/`
preserves the authored ROM, raw hardware and emulator records,
the external evidence, and absolute and signed timing results.

[Fixture and decoder](si.md#short-joybus-read-replies)

### Mixed-width Joybus READ with a common final packet

The existing short-reply ROM `1027afaf…` ran the new tape in
four independent cold direct SummerCart64 NTSC boots, with two
reciprocal pairs. Each boot detected four standard controllers
and independently verified the RX2 counters and literal reports.
The compared middle READs are 4/4/3/4 and 4/4/3/3. The final
READ is 3/3/3/3 in both arms and produced the same 64 PIF bytes
in every capture. P4 retained the seed's fourth byte `54` in
mask `0xC`. The two middle packets differed only in its receive
flag, `04` or `44`.

| Capture | Mask `0x4`, raw MI.SI Count | Mask `0xC`, raw MI.SI Count | `0xC` minus `0x4` |
| --- | ---: | ---: | ---: |
| N64 pair A | 58,498–58,548 | 61,066–61,118 | +2,518…+2,620 |
| N64 pair B | 58,509–58,558 | 61,041–61,090 | +2,483…+2,581 |
| Mupen `4ed92d59` | 58,953–58,970 | 2,293–2,309 | −56,677…−56,644 |
| ares `7e095cd1`, host width admission | 58,926–58,985 | 56,391–56,450 | −2,594…−2,476 |

The checker uses the union of the direct-console brackets for
each mask and also scores their signed contrast. BUSY clear is
recorded independently. Both native pairs matched all PIF,
guard and ACK checks and missed the mixed-width timing grade.
An ordinary four-pad boot completed all six SI operations and
reported a shortened-width skip. The archived one-pad control
still passes its INFO checks and reports its detected mask.

The independent SC64 probe measured 59,334–59,370 Count for
mask `0x4` and 61,829–61,867 for `0xC`. It uses its own tape
and observer. The Accu64 archive supplement at
`Accu64Validation/runs/1027afaffcd1bad896dce08c68487141faf7069b0678025f0d58b5002a884a88/mixed-0c/`
preserves both sources of evidence, the raw RX2 and USB captures,
and the exact native comparison.
[Mixed-width fixture and decoder](si.md#mixed-widths-with-a-common-final-four-short-read)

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

[Fixture and result fields](memory-map.md#canonical-sp-imem-doubleword-load)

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

[Fixture and result fields](memory-map.md#canonical-sp-dmem-doubleword-load)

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
[Fixture and decoder](memory-map.md#cpu-opcode-fetches-and-dependent-loads-in-idle-sp-memory)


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
[Fixture and decoder](memory-map.md#dependent-sp-local-cpu-accesses-by-instruction-issuer)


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
[Fixture and decoder](memory-map.md#absent-rdram-loads-from-halted-sp-dmem)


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

[Fixture and decoder](memory-map.md#absent-rdram-load-use-spacing-from-sp-dmem)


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

[Fixture and decoder](memory-map.md#uncached-rdram-opcode-timing-within-a-vi-line).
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

[Fixture and decoder](memory-map.md#reciprocal-vi_origin-controls).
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

[Fixture and decoder](memory-map.md#exact-48-byte-row-13-at-matched-launch-phase).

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

[Fixture and decoder](memory-map.md#exact-four-repeat-row-48-at-matched-launch-phase).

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
[Fixture and decoder](memory-map.md#mi-init_mode-command-readback)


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
[Fixture and decoder](memory-map.md#automatic-rdram-mode-readback)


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
[Fixture and decoder](memory-map.md#first-access-versus-elapsed-settling)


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
[Fixture](memory-map.md#first-access-versus-elapsed-settling)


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

[Fixture and decoder](boot.md#rdram-before-the-stage-1-clear)

## Opaque RGBA16 width and END cadence

Accu64's standalone build reproduced the authored ROM SHA-256
`39c6a79250bb129798dadfe77d26754c30681292e3b60afb17c4439be093c92f`
with libdragon `e356bf3f56f7`. Two cold direct SummerCart64 boots
with four neutral ports captured all 96 arms at 5.022 and 5.025 s
of measured relay-off time. The full color and depth hashes,
interior witnesses and outside guards agreed on both boots and
on selected ares `214dd02e` and Mupen64Plus `8c7e8fc7`.
The latest END-write aperture ended within 27 Count of its target
on both hardware runs.

| Far `24×16`, image read and Z active | 8,192 Count gaps | 16,384 Count gaps |
| --- | --- | --- |
| N64 unread bytes at the four cuts | 312, 472, 632, 832 | 312, 312, 312, 312 |
| Selected ares | 312, 312, 312, 312 | 312, 312, 312, 312 |
| Selected Mupen64Plus | 0, 0, 0, 0 | 0, 0, 0, 0 |

On the N64, the far image-read cost without Z at slow cadence
was +2,033…+2,080 Count for `24×16` and +3,412…+3,440 Count
for `48×16`. The paired width contrast was +624…+707 Count at
terminal CURRENT, +1,341…+1,398 at raw MI.DP, and +644…+764 in
the CURRENT-to-DP tail. The raw-DP image-read × Z interaction
was +644…+706 Count at `24×16` and −410…−356 at `48×16`.
Selected ares had slow image-read contrast apertures of
+1,475…+1,504 and +1,478…+1,507 Count without Z, respectively,
and its read × Z interactions included zero.

| Far N64, image read and Z active | Final END → terminal CURRENT | Final END → raw MI.DP | CURRENT → raw MI.DP |
| --- | ---: | ---: | ---: |
| `24×16`, fast | 11,529…11,646 | 15,863…15,936 | 4,284…4,341 |
| `24×16`, slow | 4,627…4,647 | 8,950…8,963 | 4,310…4,330 |
| `48×16`, slow | 7,160…7,192 | 14,083…14,107 | 6,893…6,944 |

The intervals include the CPU sampling apertures. The timing
checker requires the increasing fast backlog, the steady slow
control, and the resolved signs of the slow width and interaction
contrasts. It preserves the measured magnitudes for comparison.
Both selected engines passed the draw checks and differed on
the timing checks.

[Fixture and decoder](rdp.md#opaque-rgba16-width-and-end-cadence)

## Opaque RGBA16 framebuffer word alignment

Two cold direct SummerCart64 boots with four neutral ports used
standalone ROM SHA-256
`2228dbbc4d26e8ce0ed55bf56d8248d2e7fb90309260ac5c343fcd6ec6337683`
and libdragon `e356bf3f56f7`. The relay was off for 5.029 and 5.021 s.
Each boot passed all 32 arms. VI_CONTROL and the sampled VI_CURRENT
were zero. All END apertures ended within 52 Count of their targets.
The four cursor cuts each showed 312 unread bytes. The two 384-pixel
rectangles, unchanged far depth, full color and Z hashes and guards
passed at both placements for both image-read settings.

| Placement and image read | Final END → terminal CURRENT | Final END → raw MI.DP | CURRENT → raw MI.DP |
| --- | ---: | ---: | ---: |
| X=8, off | 1,076…1,138 | 1,985…2,059 | 887…974 |
| X=10, off | 1,211…1,279 | 2,273…2,324 | 1,002…1,075 |
| X=8, on | 2,123…2,185 | 4,060…4,118 | 1,906…1,948 |
| X=10, on | 2,264…2,328 | 4,334…4,393 | 2,042…2,093 |

| Paired X=10 minus X=8 | Terminal CURRENT | Raw MI.DP | CURRENT-to-DP tail |
| --- | ---: | ---: | ---: |
| Image read off | +87…+201 | +214…+339 | +49…+188 |
| Image read on | +79…+200 | +222…+330 | +96…+187 |
| Read-on shift minus read-off shift | −96…+88 | −60…+116 | −71…+107 |

The prior optional ares trial predicted a read-only increment of
+195…+251 Count at raw MI.DP. On hardware the positive placement
delay is present in both modes and the paired residual varies
across visits, outside that predicted band. The verifier scores
the positive shift in each mode. The residual stays observational.
Selected ares `214dd02e` and Mupen64Plus `8c7e8fc7` reproduced
the endpoint data on this same ROM, with no consistently positive
shift in either mode at terminal CURRENT or raw MI.DP.

The earlier width/cadence cartridge retains identical stripped ELF
bytes. The shared source updates its packaged debug symbols.
[Fixture and decoder](rdp.md#framebuffer-word-alignment-companion)

## Long mapped RDP tail after final SP

Two direct SummerCart64 cold boots with 5.030 s relay-off time
used NTSC, an Expansion Pak, four neutral ports and libdragon
`e356bf3f56f7`. The exact standalone ROM SHA-256 was
`421bed0d31e3708947c414516d0c9d171dde77d59fcdcf4445173ec8e5905697`.
Each boot passed two warmups and all 16 measured trials. The
59,568-byte mapped list had command hash `333EF487`. Both
cold boots and the pinned emulators agreed on color hash
`3F4095F7`, Z hash `96F24D65`, endpoint pixels and guards.

Release to raw final SP was +6…+69 Count across both modes.
At that observation both modes had 59,288…59,384 unread bytes
with raw DP clear. Visible-minus-blank unread bytes at the
first two fixed cuts were +240 and +1,328 respectively.
At +1,048,576 Count from the release target, blank retained
34,352…34,512 bytes and visible retained 37,168…37,328.

| Launch halfline and mode | Final SP → terminal CURRENT | Final SP → raw MI.DP | CURRENT → raw MI.DP |
| --- | ---: | ---: | ---: |
| 192 blank | 2,599,370…2,599,951 | 2,616,002…2,616,829 | 16,361…17,148 |
| 192 visible | 2,920,397…2,923,022 | 2,939,585…2,942,204 | 18,919…19,453 |
| 416 blank | 2,598,854…2,599,438 | 2,615,741…2,616,318 | 16,617…17,149 |
| 416 visible | 2,920,398…2,921,229 | 2,939,587…2,940,411 | 18,920…19,453 |

Most of the paired scanout delay accrued before terminal CURRENT. At halfline 192 it added +320,446…+323,394
Count to terminal CURRENT and +322,756…+325,947 to raw DP.
At 416 it added +321,216…+322,375 and +323,526…+324,670.
The paired terminal-to-DP tail adds +1,772…+3,090 and
+1,771…+2,835, respectively.

Selected ares `214dd02e` had 59,128 unread bytes at final SP
and halfline-192 raw DP at +1,940,156…+1,940,484 Count in
both modes. Selected Mupen64Plus `8c7e8fc7` also had an
outstanding range at this synthetic final SP, but all work
was fetched by the first fixed cut. Halfline-192 raw DP was
+14,544…+14,839 Count in both modes. Both emulators failed
the retained-work and scanout checks on the exact ROM.
The Castle Grounds observations motivated the fixture.
The standalone uses its own geometry and END schedule.

[Fixture and decoder](rdp.md#long-mapped-rdp-tail-after-final-sp)

## Mapped RDP backlog before the first graphics yield

Standalone ROM
`37b4eaeb27284c8085d3d748b0a3441769461d7159f1962707278c389279aacc`
completed all 54 arms across three independent direct SummerCart64
cold NTSC boots with an Expansion Pak, four neutral ports and
libdragon `e356bf3f56f7`. The two calibration boots set the per-phase
reference bands. The third passed the independent backlog and tail
grades. The verifier retains the raw samples and the observed ranges
before adding tolerance. The checks add 256 bytes for individual
cursor observations and 128 bytes for the paired early contrast.
The final-SP intervals allow 8,192 Count and the terminal-to-DP
interval allows 1,024 Count around the measured ranges.

The 59,568-byte list had hash `333EF487`, and the color and depth
hashes were `3F4095F7` and `96F24D65`. All raw SP and DP ACKs and
pixel and guard checks passed. At both launch halflines, the second
accepted END was `02D2E8` and START was `023000`. The pre-SIG0
sample and first SP yield both saw 41,024 bytes unread in the
H_START-zero arm and 41,264 visible. Raw DP was clear. The final
SP sample retained 58,728 and 58,888 bytes respectively.

| Launch halfline and mode | Final SP → terminal CURRENT | Final SP → raw MI.DP | CURRENT → raw MI.DP |
| --- | ---: | ---: | ---: |
| 192 H_START zero | 2,583,002…2,661,144 | 2,599,887…2,678,024 | 16,615…17,149 |
| 192 visible | 2,904,017…2,906,357 | 2,923,207…2,925,540 | 18,663…19,452 |
| 416 H_START zero | 2,582,482…2,583,321 | 2,599,369…2,599,945 | 16,361…17,150 |
| 416 visible | 2,904,240…2,905,625 | 2,923,431…2,924,554 | 18,664…19,453 |

Count is relative to the observed final SP bracket. The third
halfline-192 blank visit on every boot took about 2.678 million
Count to raw DP, with 35,840 bytes still unread at the last fixed
cut versus 34,032 on the other visits. The range includes both
observed groups. At 416, the paired visible-minus-blank delay
was +320,943…+323,127 Count to terminal CURRENT and
+323,486…+325,172 to raw DP.

Mupen `4ed92d59` retained 19,872 bytes before SIG0 and 16,168
at first yield in both modes. The halfline-192 DP edge was
+4,282…+4,833 Count after final SP. Ares `7e095cd1` retained
41,024 bytes at both checkpoints in both modes and took
+1,923,770…+1,924,110 Count to DP at halfline 192. Both passed
the functional controls and missed both timing grades. The
synthetic producer uses its own commands and fixed two-release
schedule. In the motivating direct-SC64 pause witness, wire poll
2617 had 39,760 unread bytes in the request-only capture and
40,096 in the active capture. Both reported CURRENT `22FDA0`,
with END `2398F0` and `239A40`, respectively.

The ROM-indexed archive under
`Accu64Validation/runs/37b4eaeb27284c8085d3d748b0a3441769461d7159f1962707278c389279aacc/`
preserves cold wire data, independent timing comparisons, exact
native packets and the default-suite comparison.
[Fixture and decoder](rdp.md#mapped-rdp-backlog-before-the-first-graphics-yield)

## Long post-SP tail with far and near depth clears

The same 59,568 mapped command bytes and hash `333EF487` as the
long post-SP fixture ran on two cold direct SummerCart64 boots of
ROM `0112ed0205b2e626c06432be24b066c9d4d3d308d62fdc1b6d5d4b49f96d8773`.
The NTSC console used its Expansion Pak, four neutral ports and
libdragon `e356bf3f56f7`. The measured relay-off intervals were
5.022 and 5.030 s. Both boots completed all 32 measured trials
and the two warmups. The far clear retained the parent color
and Z hashes `3F4095F7/96F24D65`. The near clear retained the
unpainted color and Z hashes `3281DDC5/38699DC5`. Both pinned
emulators matched those results, guarded surfaces and ACKs.

| VI mode and depth clear | Final SP → terminal CURRENT, Count | Final SP → raw MI.DP, Count | Bytes fetched from +524,288 through +1,048,576 |
| --- | ---: | ---: | ---: |
| H_START zero, far | 2,598,871…2,600,217 | 2,615,755…2,617,095 | 12,288…12,448 |
| H_START zero, near | 1,477,070…1,478,169 | 1,486,276…1,487,369 | 20,800 |
| VI disabled, far | 2,580,940…2,581,776 | 2,597,569…2,598,399 | 12,448 |
| VI disabled, near | 1,466,569…1,491,453 | 1,475,786…1,500,909 | 21,008…21,280 |

Both depth settings still had commands unread with raw DP clear
at the two cuts in that interval on all pairs. The paired
near-minus-far contrast with VI disabled was +8,560…+8,832
bytes in the late interval, −1,115,194…−1,089,736 Count to
terminal CURRENT, and −1,122,613…−1,096,907 to raw DP.
The CURRENT-to-DP tail moved by −7,957…−6,633. With H_START
zero and VI running, the corresponding signed shifts were
+8,352…+8,512 bytes, −1,122,889…−1,120,702 Count to terminal
CURRENT, −1,130,562…−1,128,388 to raw DP and −8,212…−6,892
in the tail. The depth clear changes in-flight service.

Selected ares `214dd02e` advanced 16,544 bytes in both
depth settings with H_START zero and 18,992 in both with VI
disabled. Its near-minus-far timing intervals included zero.
Stopping VI moved far terminal CURRENT by −289,105…−288,446
Count on ares versus −19,020…−17,098 on hardware. The physical
near-clear stop-VI contrast spans both signs and remains
observational. Selected Mupen64Plus `8c7e8fc7` had drained
by the first fixed cut in every arm. Both emulators failed the
separate timing checks on the exact ROM.

[Fixture and decoder](rdp.md#long-post-sp-tail-with-far-and-near-depth-clears)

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

## START/END ownership before the old FullSync IRQ

Optional test #1163 used ROM
`3b23bace946f0782294c463605ee200790bd28e73a80333343bd5178c08ed953`
with libdragon `e356bf3f56f7`. Two independent cold direct SummerCart64 NTSC
boots used an Expansion Pak and four neutral controllers. Each startup
batch and targeted rerun passed all eight arms. All 32 trials retained
the old color/depth hashes, all 32 successor pixels and both guards,
and delivered two independently acknowledged raw DP edges.

The old range was `270000…271D70`. All 16 early arms reported accepted
START/END `273000/273028`, CURRENT `273000`, STATUS `160` or `168`, and
raw MI.DP clear across the offer and snapshot. All 16 completed arms
reported CURRENT `273028`, STATUS `0A8`, and old raw MI.DP pending.
The earlier independent `3cb11ffd` cartridge measured `0E8` in its
completed controls. The gate uses the ownership, DMA_BUSY and
pending-range bits and retains the complete statuses.

| VI | Old terminal CURRENT to early START/END offer | First successor advance observed to old raw DP | Successor END observed to old raw DP |
| --- | ---: | ---: | ---: |
| Blank | +52…+206 | +3,825…+3,951 | +3,730…+3,951 |
| Visible | +52…+261 | +4,198…+4,395 | +4,198…+4,395 |

All ranges are signed CPU Count apertures. Both MI reads around each
qualifying successor cursor were clear. In six blank arms the first
advance sampled `273018`. In the other ten early arms it sampled
`273028`. This locates the sampled progress relative to the old
interrupt and retains the aperture of each cursor read. The early
post-ACK marker still held the sentinel before the END-only extension.
The completed controls had already painted it. The separate final
FullSync produced raw DP +71…+183 Count after its offer in the early
arms and +49…+136 Count in the completed arms.

On the exact new ROM, each pinned emulator failed the four early
snapshots and passed the completed controls, both interrupts and
the render checks. Mupen had already published MI.DP and CURRENT
`273028` at the early offer. Ares reported old CURRENT `271D70` with
STATUS `768` and raw MI.DP clear, then later showed successor END
before the old interrupt. The provenance index retains the earlier
independent ownership and chronology captures separately.

[Fixture and decoder](rdp.md#startend-ownership-before-the-old-fullsync-irq)

### Post-ACK successor paint

ROM `cc4d2f714013201959f0f01bd1c71e3afbc429035c0588ac4c74f35b93774ca3`
passed all 32 arms over two cold direct SummerCart64 boots
and targeted reruns. The 16 early arms reached successor
END with raw MI.DP clear on both sides of CURRENT. After
the old ACK, CURRENT stayed at successor END with STATUS
`0C0` and marker `11231123` in every sampled aperture.
The 16 completed controls reported STATUS `0A8` and marker
`913F913F` in their first post-ACK sample. Every arm passed
the second DP, acknowledgements, pixels and guard checks.

| VI | Successor END observation to old raw DP | First to last pending sample after ACK |
| --- | ---: | ---: |
| H_START zero | +3,746…+3,931 Count | +4,000…+4,162 Count |
| Visible | +4,205…+4,334 Count | +3,975…+4,161 Count |

The observer stops after the sample that crosses the
4,096-Count window. These intervals include polling
apertures. The last unchanged sample gives a lower
bound on pending paint. The later END extension and
FullSync verify final paint.

The earlier independent chronology ROM `2ecb140b` also
observed successor END before old raw DP and held paint
after ACK in all four early arms. On the new exact ROM,
selected Mupen reported `0A8` and `913F913F` immediately
after ACK in all four early arms and missed the quiet
successor END witness. Both DP acknowledgements, the
completed controls and the final pixels and guards passed.

## Draw retirement with SP DMA released after terminal CURRENT

Opt-in test #1162 used ROM
`d8711368d2de9fdc9fe13d4f02a897bf27630339e0db5c025157e9a610400c1e`
with libdragon `e356bf3f56f7`. Two independent cold SummerCart64
direct NTSC boots used an Expansion Pak and four neutral controllers.
Each initial batch and targeted repeat passed the functional and host
timing checks. All 16 draw pairs qualified, eight for each VI aperture.
MI.DP was clear on either side of both SP_STATUS writes, with SP still
parked at terminal CURRENT. Active SP advanced 261…263 rows in
blank and 320…345 rows in visible by its post-DP sample.

The intervals below are CPU Count ticks, including the sampled
edge apertures. Signed rows are paired on the same learned END
schedule and order. The decoder retains absolute Count for every
bracket and all intermediate END/CURRENT/STATUS/MI samples.

| Aperture | Arm or difference | Final END → terminal CURRENT | Final END → raw DP | Terminal CURRENT → raw DP |
| --- | --- | ---: | ---: | ---: |
| Blank | active | 59,133…59,323 | 76,357…76,619 | 17,192…17,350 |
| Blank | sham | 59,281…59,382 | 66,925…67,039 | 7,611…7,699 |
| Blank | active minus sham | -188…+42 | +9,383…+9,692 | +9,507…+9,736 |
| Visible | active | 74,131…74,535 | 97,162…98,195 | 22,709…24,056 |
| Visible | sham | 73,949…74,525 | 82,534…83,110 | 8,500…8,653 |
| Visible | active minus sham | -392…+586 | +14,358…+15,532 | +14,075…+15,556 |

The early-release NOP tails included zero in every pair, spanning
-345…+335 Count blank and -118…+537 visible. All color, depth,
SP payload, guards and ACKs passed. The timing check uses
post-fetch draw envelopes of +9,250…+10,000 blank and
+13,750…+16,000 visible, allowing at least 256 Count per side.
The NOP allowance is ±600 Count and requires the interval to span zero.

The pinned ares capture on the exact ROM qualified all four startup
draw pairs, including 156…157 real SP rows, but every draw tail
contrast included zero (envelope -88…+88 Count). The pinned Mupen
capture stopped at the shared learned arm's SP progress guard.
Those raw captures are retained separately from the hardware bounds.
The regular option-off build retains the original CPU instruction
section byte for byte. Its separate cold boot passed #1157’s existing
timing checks in both the initial batch and targeted run.

[Fixture and decoder](rdp.md#draw-retirement-with-sp-dma-released-after-terminal-current)

### Z-update control for post-fetch SP DMA

The optional `ACCU64_RDP_LATE_SP=2` build ran as #1162 on ROM
`f01125e2823081bda4dab71d3081261ef4bae1eba98cbb729a0129e890b30876`.
Two cold direct SummerCart64 NTSC boots and their targeted reruns
used an Expansion Pak, four neutral controllers and libdragon
`e356bf3f56f7`. Every visit passed the late-release, SP payload,
depth and color surface, guard and ACK checks. All eight blank
comparisons met the within-mode CURRENT match at the END offers.
Visible timing is observational. Three of the eight visible
comparisons met that cursor match in both depth modes.

The late-SP penalty is the active-minus-sham terminal-CURRENT to
raw-MI.DP interval. All values are signed CPU Count brackets.

| VI | Z update on | Z update off | On minus off |
| --- | ---: | ---: | ---: |
| Blank | +9,445…+9,712 | +6,445…+6,708 | +2,737…+3,236 |
| Visible | +13,513…+15,206 | +9,667…+10,678 | +2,835…+5,496 |

The NOP tail overlapped zero in all visits, spanning −85…+69
blank and −118…+84 visible. The extended build allows +13,250…+16,000
for its primary visible draw tail. The extra timing check requires
at least one eligible blank interval and checks each eligible
interaction within +2,400…+3,500 Count. Mode 1 keeps its original
bands. With Z update off, the blank sham CURRENT could be up to
1,120 bytes ahead of the Z-update-on sham before release. The
contrast therefore includes the render and fetch history leading
to release. The packet preserves absolute Count brackets and
the separate final-END-to-CURRENT and final-END-to-DP contrasts.

Selected ares passed the functional gates on the same ROM. Both
strict blank interactions included zero, with a combined envelope
of −110…+165 Count. Selected Mupen returned 0x80 from the learned
SP progress check and yielded no qualifying interaction. The earlier
`5d115390` research ROM independently provided two strict blank
intervals of +2,734…+2,960 and +2,714…+2,941 Count.

[Fixture and decoder](rdp.md#optional-z-update-control)

## Hit Writeback Invalidate D, SYNC and uncached stores

Standalone ROM
`4855aa6c644f1532d3034fdedef813a658fcca3590bf64f0fa7b62a2c9497080`
passed all 2,304 data arms across three independent cold direct
SummerCart64 NTSC boots with an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. The cached bodies
share address `8003B240`. The unshifted lines are at physical
`0AEAF0` and `062BF0`, which use distinct cache indices. The
separate placement adds 16 to both addresses.
[Fixture and decoder](memory.md#hit-writeback-invalidate-d-sync-and-uncached-stores)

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

[Fixture and decoder](memory.md#same-layout-short-body-controls)

## Two RGBA16 uploads before COPY readback

The standalone build reproduces ROM SHA-256
`6b18eaea248a769fd6dc791f9f3d75a9ee2428c578fdb05402d132d173814418`
with libdragon `e356bf3f56f7`. The first cold direct
SummerCart64 capture completed all seven arms, with exact
uncached sources before and after every arm and all 224
framebuffer guards intact in each arm.

| Arm | First cold result |
| --- | --- |
| Unseeded double LoadBlock | 200 correct leading texels, 56 other texels |
| Seed only | All 256 indexed tags |
| Single LoadTile overwrite | All 256 uploaded texels |
| Single width-one LoadBlock overwrite | All 256 uploaded texels |
| Seeded double LoadBlock | Original tags retained at indexes 200–255 |
| Seeded double LoadBlock with NOP | Original tags retained at indexes 204–255 |
| Seeded double LoadBlock with PipeSync | All 256 uploaded texels |

The NOP added four texels to the observed prefix and
PipeSync added another 52. The qualification records
these exact indexes and scores the retained tagged suffix
without fixing its length. The earlier warm-up pixel
probe `b2510e7108c0ef24` also had 200 correct leading
texels and 224 intact guards. The new seeded arms show
the source of the unchanged suffix directly.

Both pinned emulator runs on the exact cartridge
completed the functional controls and fully overwrote
TMEM in both double-load arms. They miss the retained
suffix check. The archive keeps the raw pixel arrays,
source witnesses and separate CURRENT/raw DP brackets.

[Fixture and decoder](rdp.md#two-rgba16-uploads-before-copy-readback)

## In-flight LoadBlock destination redirect

The standalone two-bank cartridge rebuilds as ROM SHA-256
`32db44cfff6895a3bdd5aa933bc021208fc0ff5815dcdbf7cbce95d188d8919e`
with libdragon `e356bf3f56f7`. The original cold direct SummerCart64
capture and two independent cold repeats passed all 24 arms.
Every arm verified all four uncached sources, both seed readbacks,
all framebuffer guards and the raw DP completions and acknowledgements.

In all three SetTile-only arms, bank 0 held first-source texels
0–203 and seed tags 204–255. Bank 1 held seed tags 0–203 and
first-source texels 204–255 at the original offsets. In the full
NOP pair, bank 0 kept the same suffix of its seed and bank 1 held
all of the second source. PipeSync, LoadSync and TileSync in that
slot preserved both complete loads. SetTextureImage alone and a
second LoadBlock on a separate tile preserved the first full upload.
The checker records every tagged range and scores a matching split
without fixing its position.

The pinned ares and Mupen64Plus packets on the exact ROM passed
the source, seed, guard and completion checks. Both filled bank 0
with the entire first source and left bank 1's seed unchanged in
the SetTile-only arm. Both missed the retained bank 0 suffix in
the full NOP pair. The earlier seven-arm standalone ROM also
rebuilds byte for byte after sharing the guest's submission code.

[Fixture and decoder](rdp.md#in-flight-loadblock-destination-redirect)

## Paced END-only LoadBlock redirect

The standalone timing holdout rebuilds as ROM SHA-256
`b5636a996ec20565b715dc6edc06fcbc129a83652af53bf6503ae8755aadf60e`
with libdragon `e356bf3f56f7`. The original cold direct SummerCart64
capture and two independent repeats passed all 39 arms. Every arm
verified both indexed seeds, all uncached sources, framebuffer
guards, and terminal CURRENT and raw DP with acknowledgement.

| Planned Count | Measured END-to-END gap | STATUS before append | First-source texels in bank 0 |
| ---: | ---: | ---: | ---: |
| 0 | +157…+208 | `0A0` | 204 |
| 96 | +158…+184 | `0A0` | 204 |
| 192 | +232…+281 | `0B0` | 256 |
| 384 | +424…+463 | `0A8` | 256 |

These matching-tile arms all observed CURRENT at the prefix END
before the append. The bulk control and both early arms left
first-source texels 0–203 in bank 0 and redirected 204–255 to
matching bank 1 offsets. Both late arms and all eight controls
using SetTextureImage or another tile preserved the full first
upload and bank 1 seed. The checker grades the matched bank
contents, with the exact split, status and Count gaps retained
as observations. The overlapping early brackets constrain a
window for this schedule. They leave the beat rate unresolved.

Both selected emulator packets reproduced byte for byte on the
exact standalone ROM. Every arm passed the source, seed,
guard and completion controls. Both emulators put the entire
first source in bank 0 and retained bank 1's seed at every
tested gap and in the bulk arm.

[Fixture and decoder](rdp.md#paced-end-only-loadblock-redirect)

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
[Overlay and RDRAM layout](development.md#test-overlays)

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
[Overlay layout](development.md#test-overlays)

## Short width-one RGBA16 LoadBlock

Standalone ROM
`1f4343c1975465d51026a7ca1aaf32e9dd7922b3f76ec1d3544539900499c04c`
passed 144 measured arms on three independent cold direct
SummerCart64 NTSC boots with an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. Each boot used
four reciprocal comparisons at each size and page offset.
The width-one RGBA16 loads use tile 7, S=T=0, zero line and
zero TMEM base. The paired lists differ in the 16 LoadBlock
slots, each replaced with a NOP following the same LoadSync.
[Fixture and decoder](rdp.md#short-width-one-rgba16-loadblock)

The table pools the signed LoadBlock-minus-NOP intervals
across all three placements and cold boots. Count is measured
from the actual END offer bracket.

| Each upload | Accepted END | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: |
| 128 B, DXT 1024 | −123 to +139 | +7 to +790 | +659 to +1,274 |
| 512 B, DXT 512 | −123 to +123 | +928 to +1,749 | +2,643 to +3,657 |

At the second scheduled sample, the 128-byte and 512-byte
load lists still had 56 and 136 bytes unread respectively.
The NOP controls had reached END. All 72 load arms observed
terminal CURRENT with raw MI.DP still clear. From terminal
CURRENT to raw DP, the absolute intervals were 515–1,146 Count
for the 128-byte shape and 1,536–2,136 for the 512-byte shape.
Actual Count apertures and up to 273 Count of sampling
lateness are preserved.

Each placement contrast below compares the load list to
its matched page-zero load list. All four pairs overlap zero.

| Each upload | Page offset | Terminal CURRENT | Raw MI.DP |
| --- | --- | ---: | ---: |
| 128 B | `180` | −147 to +275 | −396 to +396 |
| 128 B | `780` | −150 to +220 | −396 to +203 |
| 512 B | `180` | −211 to +404 | −203 to +395 |
| 512 B | `780` | −212 to +404 | −204 to +397 |

All TMEM COPY readbacks, source pixels and guards passed.
The timed-list TMEM counter rose by 596–716 for the
128-byte load lists and 3,274–3,566 for the 512-byte lists.
The NOP controls measured zero.

The first two boots set the baseline bands with 256 Count
of slack per side, rounded outward to 128. They score raw
DP for both sizes and terminal CURRENT for the 512-byte
arm. The third cold boot passed all bands. Exact-ROM ares
`c2f77240a7e0` and Mupen `5156cb4d0d40` both passed the
readback and guard checks, reached END by the first
CURRENT sample and missed all 36 timing checks. The
ROM-indexed archive retains the raw USB and per-trial
brackets and the exact native receipts.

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
[Fixture and decoder](cpu.md#mi-interrupt-recognition-in-a-cached-branch-loop)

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
[Fixture and decoder](memory.md#cached-word-pair-issue)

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
[Fixture and decoder](memory.md#same-word-load-pairs)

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
[Fixture and decoder](memory.md#mixed-hit-load-pairs)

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

[Fixture and decoder](memory.md#cached-byte-pair-issue).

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

[Fixture and decoder](memory.md#cacheable-tlb-byte-copies).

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

[Fixture and decoder](memory.md#cached-zero-fill-across-a-vi-h_start-write)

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
[Fixture and decoder](memory.md#first-pass-cache-timing-under-vi-scanout)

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

[Fixture and decoder](memory.md#cached-zero-fill-within-one-vi-line)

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
[Fixture and decoder](memory.md#first-cached-store-under-shifted-vi-h_start)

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
[Fixture and decoder](memory.md#cached-store-crossing-with-h_start-closed)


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

[Fixture and decoder](memory.md#reciprocal-vi-origin-and-cpu-cache-placement)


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
[Fixture and decoder](memory.md#indexed-d-cache-writeback-and-invalidate-under-vi)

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
[Fixture and decoder](memory.md#indexed-d-cache-writeback-placement-and-ordered-reads)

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
[Fixture](memory.md#indexed-d-cache-writeback-placement-and-ordered-reads)


## Serialized domain-1 PI timing under VI

Standalone ROM
`43bd4d2fe05cc5bd30a4733f83a2f696ce848ca11f42ffc47c9e96af471918ed`
completed 324 transfers on three independent cold NTSC boots
with direct SummerCart64, an Expansion Pak, four neutral
controllers and libdragon `e356bf3f56f7`. All payload, guard,
terminal cursor, ACK and duplicate-completion checks passed.
The three blocks used the same RDRAM destination on every
visit and were issued at VI halflines 208, 288 and 368.
PI domain-1 LAT/PWD/PGS/RLS read back as `40/12/07/03`.
[Fixture and decoder](memory.md#serialized-domain-1-pi-dma-under-vi-scanout)

The table pools the 162 issue-to-raw MI.PI brackets from
the three cold boots. Offsets are bytes into a 512-byte
PI page. The paired column subtracts the blank bracket from
the visible bracket at the same offset, block and visit.

| Offset | Block | H_START zero (Count) | Visible (Count) | Visible minus blank (Count) |
| ---: | :--- | ---: | ---: | ---: |
| 0 | First 4,096 B | 36,531–36,629 | 36,606–36,777 | −23 to +245 |
| 0 | Second 4,096 B | 36,490–36,567 | 36,606–36,679 | +39 to +188 |
| 0 | Final 2,528 B | 22,525–22,634 | 22,641–22,675 | +17 to +150 |
| 2 | First 4,096 B | 36,532–36,556 | 36,784–36,841 | +228 to +309 |
| 2 | Second 4,096 B | 36,532–36,588 | 36,669–36,705 | +81 to +172 |
| 2 | Final 2,528 B | 22,515–22,549 | 22,622–22,679 | +74 to +163 |
| 256 | First 4,096 B | 36,543–36,654 | 36,679–36,777 | +25 to +233 |
| 256 | Second 4,096 B | 36,543–36,588 | 36,669–36,728 | +81 to +181 |
| 256 | Final 2,528 B | 22,589–22,688 | 22,693–22,717 | +5 to +128 |

The first two cold boots set the decoder's grading bands
with 64 Count of slack on each side, rounded outward
to 20 Count. The third cold boot passed every band.
On the exact same ROM the pinned Mupen core `5156cb4d0d40`
missed 9 of 54 bands, and the pinned ares executable
`c2f77240a7e0` missed 51 of 54. Both passed the functional
checks.

The raw observer holds CPU delivery until after observing
the edge. On the first block, raw MI.PI to the unmask request
was 42–135 Count and the request to the post-ACK libdragon
callback was 180–978 Count. On the last two blocks those
intervals were 43–96 and 180–375 Count. The separate observer
leaves delivery enabled throughout. Its callback to token post
took 46–106 Count, and the post to foreground receipt took
29–116 Count. Those software intervals are observations.
The original title measurements bracket a different endpoint
at kernel handling.

## Fixed-cadence retained mapped DPC work

Standalone ROM
`d3634d68e2df495f5eb05b68315df82c9f352827bde487b8f97188efede663cd`
passed 96 measured arms and six warmups on three independent
cold NTSC N64 boots. All used direct SummerCart64 boot, an
Expansion Pak and libdragon `e356bf3f56f7`. The older paced
fetch and cursor visits variants retain their qualified loadable
ELF bytes. The new fixture reuses their original synthetic draws,
texture data and fixed 26-offer cadence.
[Fixture and decoder](rdp.md#retained-mapped-work-with-a-fixed-mi-polling-schedule)

The final END write brackets in paired scanout modes differ
by −7 to +7 Count across both observers. The first timed
CURRENT read at halfline 192 sees 12,928 bytes unread in
blank and 13,568 visible. At halfline 416 it sees 12,768
and 13,328 respectively. The cursor observer saves its last
nonterminal value, which was 48–160 bytes short of END across
the three boots. The terminal CURRENT, raw DP, ACK, both
color/depth hashes and guards passed independently.

Each row gives the signed visible-minus-blank interval.
The first two cold boots set the rounded grading bands.
The third cold boot passed those bands with the same ROM.

| Count interval | Halfline 192 | Halfline 416 | Qualified band |
| --- | ---: | ---: | ---: |
| Final END to terminal CURRENT | +96,749 to +98,064 | +96,492 to +98,065 | +95,000 to +99,500 |
| Final END to raw DP, MI-only | +98,802 to +99,598 | +98,803 to +100,105 | +97,500 to +101,500 |
| Final END to raw DP, with CURRENT reads | +98,805 to +100,107 | +98,805 to +100,362 | +97,500 to +102,000 |
| Terminal CURRENT to raw DP | +1,513 to +3,091 | +1,515 to +2,840 | +750 to +4,000 |

The sham bounds the change in the raw DP interval when CURRENT
reads are added. At halfline 192 the cursor-minus-sham interval
is +242 to +1,290 Count in blank and +499 to +1,549 visible.
At halfline 416 it is +499 to +1,038 in blank and −12 to +2,059
visible. The packet retains the CPU polling apertures for both endpoints.

Both selected native runs used the exact standalone ROM.
Mupen core `5156cb4d` and ares executable `c2f77240` pass the
functional checks. Every paired fetch and DP contrast contains
zero on both engines. Both miss all 32 signed timing comparisons.

A separate 731-offer parked-list experiment measured the same
two endpoints on one cold direct SummerCart64 boot per scanout
arm. The only porting change to the probe was its post-publication
exporter. Its timing complements the authored fixture and uses
its own command data and schedule.

| Parked-list observer | Final END to terminal CURRENT, visible | H_START zero | Terminal CURRENT to raw MI.DP, visible | H_START zero |
| --- | ---: | ---: | ---: | ---: |
| N64 | 336,400–336,555 | 281,982–282,137 | 4,123–4,410 | 3,993–4,279 |
| Retained Mupen trial | 220,893–221,037 | 220,893–221,037 | −130 to +139 | −130 to +139 |
| Selected ares | 305,961–306,116 | 305,961–306,116 | 3,447–3,737 | 3,447–3,737 |

The parked-list hardware intervals give a visible-minus-blank
fetch delay of +54,263 to +54,573 Count and a tail contrast of
−156 to +417 Count. In the Mupen trial the absolute tail brackets
overlap zero at the probe’s polling cadence. The parked-list
receipts are
`sc64-f7-prior-end-parked-terminal-hardware-01.json`,
`sc64-f7-prior-end-mupen-parked-terminal-01.json` (retained,
burst reserve off) and
`sc64-f7-prior-end-ares-parked-terminal-01.json`
in the SM64 lower-poll4044 reports.

| Raw packet | SHA-256 |
| --- | --- |
| N64 cold A | `42241b0134693a3ba9f1469c486b314a63bed6a7a940f5f96e72b487fb54370d` |
| N64 cold B | `cce1c5beae67e1b28762e67f00241211909463bd7ca53916d6af8535a78ca3f0` |
| N64 cold timing holdout | `ef8ddfdd0a9a131c259af0baaf0b455914c9117938768a7f3d82e0054376099e` |
| Selected Mupen | `caa69088de86702ccb4a11f81784b0d54ebf66742705d58a1b04bca5926ba309` |
| Selected ares | `f2a953fc47b339659313471d3fe2cca4d839517d87f08442178a4c56f6a7b543` |

The ROM-indexed qualification archive preserves the raw captures,
signed Count results and exact native component receipts.

## Retained mapped DPC work with AA0 and AA1

Standalone ROM
`efab6a3dfc7b7d5c8e9827d0da8d78aa5c3be10b30515d6f9e36094123dca4af`
passed 192 measured arms and six warmups on three independent
cold direct SummerCart64 NTSC boots with an Expansion Pak,
four neutral controllers and libdragon `e356bf3f56f7`.

Within each visit, AA0 (`0x13016`) and AA1 (`0x13116`)
used the same generated 17,904-byte list at `00023000` with
command hash `C29D9EA7`, the original 26 END deadlines, and
identical VI geometry. Each AA mode ran visible and H_START zero.
SP was halted and AI idle. The output and guard checks, terminal
cursors, and DP acknowledgement passed in every arm.
[Fixture and decoder](rdp.md#retained-mapped-work-with-aa0-and-aa1)

At the same aperture, the paired actual final END write brackets
differed by −6 to +7 Count across AA settings.
The following intervals pool all three cold boots. The last
two columns give the absolute tail to the first raw MI.DP.

| Launch halfline | AA | END to terminal CURRENT, blank | Visible | Visible minus blank | CURRENT to raw DP, blank | Visible |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 192 | AA0 | 571,147–571,932 | 668,171–668,961 | +96,495 to +97,814 | 16,353–17,144 | 18,911–19,449 |
| 192 | AA1 | 568,585–568,863 | 598,025–598,814 | +29,165 to +30,227 | 16,352–17,144 | 17,123–17,914 |
| 416 | AA0 | 571,402–571,933 | 668,172–669,216 | +96,497 to +97,812 | 16,353–17,143 | 18,656–19,449 |
| 416 | AA1 | 568,586–568,862 | 597,769–598,814 | +28,910 to +30,228 | 16,355–17,144 | 17,120–17,914 |

The next table subtracts the AA1 scanout effect from the
matched AA0 effect. Raw MI-only sampling keeps the same Count
deadlines without the additional CURRENT reads.

| Count interval | Halfline 192 | Halfline 416 |
| --- | ---: | ---: |
| Final END to terminal CURRENT | +66,525 to +68,645 | +66,529 to +68,902 |
| Final END to raw DP, MI-only | +67,816 to +69,403 | +68,329 to +70,424 |
| Final END to raw DP, with CURRENT reads | +67,820 to +70,168 | +68,072 to +70,676 |
| Terminal CURRENT to raw DP | +214 to +2,859 | +470 to +3,119 |

The first two cold boots set each signed band across both
phases using 1,024 Count of slack on each side rounded
outward to 500 Count. The third cold boot passed every band.
The ROM-indexed archive preserves the raw USB packets, the
same-ROM native packets and all per-visit brackets.

Pinned Mupen core `5156cb4d0d40` and ares executable
`c2f77240a7e0` passed the functional checks. Both missed
88 of 96 timing checks, including every fetch scanout
contrast and every cross-AA fetch contrast. The separate
731-offer game probe motivated the comparison.

### Intermediate CURRENT with AA0 and AA1

Two cold direct NTSC SummerCart64 boots of
`6c8290673ce123c339357fd47fc5c841a1c606714ba88484b99c3c8e9e33f12d`
passed all 64 measured arms and two warmups each. The boots
used an Expansion Pak, four neutral ports and libdragon
`e356bf3f56f7`. The command hash remains `C29D9EA7`. The same
96 0F draws and texture loads use the original 256-pixel color
and depth stride, separate 320-wide scanout, and fixed RDRAM
addresses. Every arm keeps the 26 END deadlines and verifies
rendered data, guards and raw DP acknowledgement. The actual
final-END AA0-minus-AA1 issue brackets span −34 to +7 Count
at the same aperture and observer.

The following signed Count bands pool four reciprocal visits
per beam phase on each boot. The first two landmarks are
confirmed under raw MI.DP clear in all four AA/visibility arms.
The bounds use the corresponding actual final END bracket
and retain the last lower CURRENT observation.

| Launch halfline | Observation | AA0 visible minus blank | AA1 visible minus blank | AA0 penalty minus AA1 |
| ---: | --- | ---: | ---: | ---: |
| 192 | CURRENT START+6,016 | +33,260 to +33,815 | +9,964 to +10,772 | +22,490 to +23,845 |
| 416 | CURRENT START+6,016 | +22,252 to +23,316 | +6,383 to +7,442 | +14,810 to +16,679 |
| 192 | CURRENT START+14,976 | +77,803 to +79,122 | +23,277 to +24,594 | +53,467 to +55,342 |
| 416 | CURRENT START+14,976 | +78,045 to +79,123 | +23,274 to +24,341 | +53,727 to +55,847 |
| 192 | Terminal CURRENT | +96,239 to +97,811 | +28,908 to +30,483 | +66,011 to +68,132 |
| 416 | Terminal CURRENT | +96,493 to +97,814 | +28,907 to +30,227 | +66,524 to +68,902 |
| 192 | Raw MI.DP | +98,803 to +100,110 | +29,684 to +30,988 | +67,815 to +69,658 |
| 416 | Raw MI.DP | +98,801 to +100,109 | +29,682 to +30,988 | +68,070 to +70,424 |

The cross-AA contrast in the terminal-CURRENT-to-DP tail is
+213 to +3,114 Count across both phases. The MI-only observer
also reproduces the raw DP contrast. Both boots captured six
common intermediate offsets at every visit. The verifier uses
the first common offset in each of the two windows and grades
their signed directions. The original terminal bands pass on
both boots.

Exact ares `07f7bfc` (executable `be161b0ad9d9`) first reads
START+6,784, past the early window. It captures the three later
offsets with the AA contrast spanning −548 to +803 Count.
Mupen core `909f72251692` first reads terminal CURRENT in all
arms. Both pass the endpoint and interrupt checks. The native
captures use lock `610540fd6873`. Raw hardware and native
packets with per-visit Count, STATUS, MI and beam evidence are
under
`Accu64Validation/runs/6c8290673ce123c339357fd47fc5c841a1c606714ba88484b99c3c8e9e33f12d/`.
The original AA terminal cartridge rebuilds with the same ELF
load segments. Cold default batches at `883c0ca` and `4e8e176`
agree on all 873 stable IDs, with only the displayed revision
changing in the default load image.
[Fixture and decoder](rdp.md#intermediate-current-with-aa0-and-aa1)

### Repeated texture uploads at pre-END cuts

Two independent cold direct NTSC SummerCart64 boots of
`f0328477d1cba747d5a591228110eaf0157bbfd4535a3483f7a0a3f802f7e836`
passed all 32 measured arms and two warmups each, with an
Expansion Pak, four neutral ports and libdragon `e356bf3f56f7`.
Both blank halfline launches use the same mapped list and
offer deadlines as `6c829067`. The original stream hash is
`C29D9EA7`. The resident stream's hash is `0E8A70A7`, with
the first 12 LoadBlock qwords replaced by NoOps. Both arms
prime the same first-half texture before the paced work.
The color and depth hashes, source texture hash, guards,
accepted ENDs and raw DP acknowledgement all pass.

For each of the six sampled cuts, the two streams reach
the same CURRENT in all physical visits. The table pools
both launch phases and boots. The TMEM column subtracts
each arm's pre-launch baseline and then reports uploads
minus NoOps in DPC_TMEM counter units.

| Before END index | CURRENT from START, both streams | Extra TMEM counter ticks with uploads |
| ---: | ---: | ---: |
| 2 | 440 bytes | +34 |
| 4 | 1,000 bytes | +34 |
| 8 | 1,720 bytes | +68 |
| 12 | 2,528 bytes | +102 |
| 16 | 3,248 bytes | +136 |
| 25 | 4,976 bytes | +238 to +320 |

Replacing the 12 uploads advances terminal CURRENT by
491–1,557 Count and raw MI.DP by 501–1,549 Count across
both observers. The signed change in the terminal-to-DP
tail is −793 to +790 Count. Substituting real reads for the
dummy reads changes raw DP by −523 to +526 Count. The
last END issue brackets differ by −7 to +7 Count between
the uploads and NoOps.

Selected ares `07f7bfc` (executable `be161b0ad9d9`) reads
START+6,784 at the pre-final cut in both arms, 1,808 bytes
ahead of this cartridge's console captures. The first
of the six cuts already reads 240 bytes ahead. Both ares
and Mupen core `909f72251692` complete the frame and guards
with zero sampled TMEM counter differences and raw DP
contrasts that include zero. The native captures use lock
`610540fd6873`. The console retires the NoOp list sooner
and has equal fetch progress at every measured pre-END
cut. This bounds the contribution of these repeated
uploads to the sampled cursor lead for this workload.

The qualified AA/CURRENT load image still matches its
archive. Exact paired apertures, wire captures and build
pins for the companion are in
`Accu64Validation/runs/f0328477d1cba747d5a591228110eaf0157bbfd4535a3483f7a0a3f802f7e836/`.
The cold default batches for `a685554` and `cfb7380`
agree on all 873 stable IDs. Their default load images
differ only in the displayed revision.
[Fixture and decoder](rdp.md#repeated-texture-uploads-at-pre-end-cuts)

### Triangle-2 depth visibility at the first upload cut

Standalone ROM
`cdb9621b460100bcde433bc975c8acd3b99056e8c53ea9b8005f75d8ec32f98f`
uses the exact original textures, triangle words, stream variants
and 26 END offers. Two direct SummerCart64 cold boots used NTSC,
an Expansion Pak, four neutral controllers and libdragon
`e356bf3f56f7`. Each completed 224 measured arms and two warmups.
All final color, depth and texture hashes, guards, END acceptance
and raw DP/ACK checks passed.

Four placements combine color/depth bases `02B820/03C020` with
`22B820/23C020` independently. Each placement uses both resident
and upload streams at halflines 192 and 416 in reciprocal order.
Timed depth reads leave the original Z clear unchanged. Independent
acknowledged command prefixes authenticate the first two triangles'
depth values and the different values from draws 3 and 4 at the same
pixels.

| Color/depth placement | CURRENT around the triangle-2 reads | Triangle 1 | Triangle 2 early | Triangle 2 late |
| --- | ---: | ---: | ---: | ---: |
| Both original | START+440 | `30003000` | `FFFCFFFC` | `FFFCFFFC` |
| Only depth high | START+680 | `30003000` | `2F402F40` | `FFFCFFFC` |
| Only color high | START+680 | `30003000` | `2F402F40` | `FFFCFFFC` |
| Both high | START+440 | `30003000` | `FFFCFFFC` | `FFFCFFFC` |

Both upload streams agree at all three depth tags on both boots,
and raw MI.DP is clear through the cuts. The early and late
triangle-2 LW brackets span +16,277 to +16,333 Count from the
beam anchor. The separate cursor-only rows on the high shared
placement record +440 or +520 with NoOps. The two triangle-2
reads on that placement each retain +440 on both sides.
174 of 192 read/sham Count brackets intersect, including 61
of 64 pairs for the early triangle-2 word. All observations
and their signed brackets are retained.

The split placements establish an early triangle-2 write before
END offer 2 with CURRENT stable at +680. The shared placements
establish that both watched triangle-2 words still contain the clear
value while CURRENT holds +440 over the read. Issue time in the
shared case remains unresolved by those writes.

The independent cursor-only controls bracket terminal CURRENT
570,635–572,190 Count after final END with both original surfaces,
and 399,881–401,948 after splitting the surfaces. Raw MI.DP is
587,515–588,807 and 413,178–415,239 Count, respectively. The
terminal-to-DP interval is retained separately. Two later-read
scouts captured the same depth values and are archived with their
own readout code and timings.

The exact selected ares executable `be161b0ad9d9` reproduced
START+680 before and after the depth read in every layout, stream
and visit. All three watched words still read the clear value
`FFFCFFFC` at the cut. Its prefix and final checks pass. The
parent ROM's passive ledger confirms that triangle 2 issues
at START+440 and ares then fills to START+680 while triangle 2
is active. The new observation records CPU-visible RDRAM and
cannot identify a hidden issue instant on its own.

The archive at
`Accu64Validation/runs/cdb9621b460100bcde433bc975c8acd3b99056e8c53ea9b8005f75d8ec32f98f/`
retains raw packets, SC64 wire frames, exact
build and passive ledger pins, separate original no-read and
read/sham rows, and terminal CURRENT and MI.DP brackets.
The parent cartridge retains matching ELF load segments.
The default cold batches for `361c2c2` and `5887de1` match
all 873 stable IDs. Their default load images differ only in
the displayed revision.

[Fixture and decoder](rdp.md#triangle-2-depth-visibility-at-the-first-upload-cut).

## Visible graphics yield with mapped work unread

ID 1158 matched on two independent cold SummerCart64 direct NTSC
boots and a targeted USB rerun after each boot. Each sweep ran nine
trials in reciprocal order using an Expansion Pak, four neutral
controller ports and libdragon `e356bf3f56f7`. The scoped FAST ROM
SHA-256 was
`67390a2b30442064e4198a482d8ddb46bb9e92b66ec2b38ea56b32ee905affe5`.
The scoped skip list limits unrelated telemetry. All 36 trials
matched their IRQ, cursor and surface controls.
[Fixture](rdp.md#mapped-backlog-across-visible-graphics-yield-and-resume)

The live arm issued SIG0 during its first graphics segment and took
a yielded SP after the first END. It resumed under visible RGBA16
scanout with the same DPC CURRENT. The prefix includes a rectangle
after its NOP block, so the unread bytes include a draw. The END
offers moved to `1FD0A8` and `1FD0F8` with CURRENT still at
`1FCEC0`. The following table gives the joint CPU read apertures
over all live visits, relative to the actual audio release bracket.

| Live sample | DPC END / CURRENT | Unread bytes | Count from audio release |
| --- | --- | ---: | ---: |
| Yield | `1FD078 / 1FCEC0` | 440 | −23,614 to −23,091 |
| Before graphics resume | `1FD078 / 1FCEC0` | 440 | −17,792 to −17,523 |
| After graphics resume | `1FD078 / 1FCEC0` | 440 | −17,491 to −17,238 |
| Final graphics SP | `1FD0F8 / 1FCEC0` | 568 | −5,098 to −4,745 |
| Before audio release | `1FD0F8 / 1FCEC0` | 568 | −292 to −46 |

Raw final graphics MI.SP was −5,188 to −5,069 Count in the live
arm and −11,542 to −11,414 in the no-yield arm. The no-yield arm
also had 568 bytes unread at final SP and audio release. Its three
graphics segments issued through one release. Raw DP arrived
+289,726 to +290,373 Count after audio release in the live arm and
+289,552 to +290,115 in the no-yield arm. The drained control waited
for the accepted prefix to fetch before resume and ACKed FullSync
before audio. It retained 440 bytes at yield, zero on both sides of
resume, and zero at audio. Its raw DP bracket was −872 to −315 Count
relative to audio. Absolute timing remains unsigned in the launch
clock records and signed relative to the audio release aperture.
The guest scores the observed ordering and unread draw work.

On the exact ROM, selected Mupen with core `5156cb4d`,
paraLLEl-RSP `c810c852`, and Angrylion `1f13167d` reports
`0x062424`. It yields and resumes in its first live trial with
zero unread bytes at both apertures. Final graphics SP and
audio release also see zero in both the first live and no-yield
arms. The next drained trial stops before final graphics SP.
The separate SM64 bus-reservation receipts motivate the fixture.

The neighboring #382 and #1151 rows matched on both targeted
runs. An intermediate build shared the #1151 drain observer and
changed its compiled polling cadence. The pre-change SC64 control
matched #1151 at +155,294 to +155,818 Count from terminal CURRENT
to raw DP. The shared observer gave +157,478 to +158,031 and
failed its tail checks. The independent observer restored the
existing test to +155,393 to +155,809 Count on the final cartridge.

| Console capture | Raw wire SHA-256 |
| --- | --- |
| Cold A and targeted selections | `f84b9a133fdd9171034229b6f65fb1d8dbfa0ba2ede5c424e05d5d7484977708` |
| Cold B and targeted selections | `7fb46f12b8b174ef8201fd3d0c3cdfd15588e484032b6ed907985c42fc1e2555` |

The ROM-indexed validation archive contains the exact ELF and ROM,
USB packets, decoded signed brackets, emulator and game receipts,
and the pre-change and shared-observer controls.

## Command fetch and raster work under matched-END SP DMA

ID 1157 passed on two independent cold SummerCart64 direct
boots and a targeted USB run after each boot. The N64 used an
Expansion Pak, four neutral controller ports and libdragon
e356bf3f56f7. The exact scoped FAST ROM SHA-256 is
b02d32fc2492aa811356c90f03d4da1bc24412d5cca4161b7742fc75126fedef.
The existing batch-skip option limited unrelated telemetry.
All 64 measured arms and 16 learning runs matched their
surface, SP DMA and IRQ acknowledgment controls.
[Fixture and decoder](rdp.md#command-fetch-and-raster-work-under-the-same-sp-dma)

All learned replays started their END writes 4–6 Count after
the recorded deadlines. Active and idle pre-write timestamps
were within two Count. Both VI modes started at half-line 192.
Each stream occupied 7,536 bytes and made nine END offers.
The in-page 320-byte SP read started at physical 279400.

The table gives active minus idle. Opening bytes use the
+256 Count sample, and the final cursor bytes use the first
read after final END. Terminal fetch and raw DP are measured
from each run's actual final END bracket. The tail has its own
CURRENT-to-DP comparison.

| VI | Workload | Opening CURRENT, bytes | Final-offer CURRENT, bytes | Terminal CURRENT, Count | Raw MI.DP, Count | Post-fetch tail, Count |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Blank | NOP | −728 to −648 | 0 | +372 to +480 | +362 to +442 | −102 to +54 |
| Blank | Draw | −704 to −648 | −1,488 | +146,614 to +147,597 | +156,687 to +157,564 | +9,876 to +10,209 |
| Visible | NOP | −664 to −568 | 0 | +560 to +685 | +561 to +655 | −116 to +85 |
| Visible | Draw | −744 to −568 | −1,648 | +217,197 to +221,258 | +231,034 to +236,102 | +13,745 to +15,788 |

The +256 Count aperture caught each NOP arm partway through
the shared burst. It spanned +256 to +318 Count relative to
the first END write bracket. The second aperture spanned
+512 to +587 Count across all arms and retained a −1,144
to −904 byte lag. At DP the active draw arms had completed
4,389–4,410 SP rows in blank and 5,294–5,384 in visible.
The NOP arms had completed 1,142–1,143 and 1,072–1,074,
respectively. Draw and NOP finish with verified surface
hashes and different color/depth outcomes.

The console calibration cart first sampled CURRENT too soon
to see advance in the opening burst. It also observed 144–145
Count of nominal cold learning-write lateness. The qualified
cart retains that first sample, adds the two later apertures,
and uses #1156's 256-Count nominal learning allowance.
Matched replay lateness is checked separately. The host
timing check uses rounded allowances around the signed bands.

On the exact qualified ROM, selected ares v21 214dd02e
passes the guest's functional row. Its opening and final
cursor contrasts are zero and its raw DP contrasts include
zero. Selected Mupen64Plus 4c5b7f3f reports flag 80
because the SP DMA loop has finished before the expected
observation. Its cursor and raw DP contrasts also miss
the hardware timing check. Native RDRAM captures retain
the full paired timing and SP records. This independent
workload has its own hardware expectations.

| Console capture | Raw wire SHA-256 |
| --- | --- |
| Cold A and USB selection | 297fd0a24690b431fbb53359ff1ac77ec0b8e5e0045fbce1725e77dca753bd36 |
| Cold B and USB selection | 9ddd63da91ac5b56f25940a1834a9d848e4b6a5a37a0c26be2baa9fc158a3b54 |

The archive indexed by the qualified ROM SHA-256 retains
the exact ROM, raw wire, decoded intervals and emulator
component receipts.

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
All nine observations match. [Fixture](cpu.md#eret-return-targets-and-cached-reservations)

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

## Cold RDRAM before the Stage 1 clear

Five cold boots on an NTSC N64 with an Expansion Pak used
SummerCart64 and libdragon `e356bf3f56f7`. The standalone ROM
SHA-256 was
`7758d52282ba9bc3041d34f57e4ae6b115545e92e344ee4cdbab9c56e5b2c27f`.
All five entered Stage 1 with RI_SELECT `00` and sampled at `14`,
after the SDK's mapping and calibration and before its bulk clear.
The loaded DMEM and ELF witnesses, disjoint initialized-word
readback and subsequent zero checks passed in every run.
[Fixture and decoder](boot.md#rdram-before-the-stage-1-clear)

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

## Paced DPC cursor visits and in-flight surfaces

Two independent cold NTSC N64 boots used SummerCart64 direct boot,
an Expansion Pak and libdragon `e356bf3f56f7`. ROM
`4c9fa38574289127374e4793171ec30f3cc0210f6ef5c1b149d29d1bc6c4b929`
completed 48 measured arms and four warmups. The command checksum
`C29D9EA7`, physical buffer addresses, terminal color/depth hashes,
guards and DP acknowledgment match the original paced fetch fixture.
[Fixture and decoder](rdp.md#first-sampled-cursor-visits-and-in-flight-surfaces)

The table gives paired visible-minus-blank Count relative to actual
final END in the color/depth readout arm. Both ends of each timing
bracket contribute to the signed contrast.

| Landmark | Halfline 192 | Halfline 416 |
| --- | ---: | ---: |
| Group 8 | +33,577 to +34,646 | +22,081 to +22,788 |
| First cyan triangle | +53,983 to +54,912 | +42,642 to +43,455 |
| First cyan group | +56,404 to +57,383 | +45,064 to +45,872 |
| Group 20 | +78,444 to +80,046 | +78,195 to +78,986 |
| Terminal CURRENT | +97,620 to +99,113 | +97,166 to +97,884 |
| Raw MI.DP | +100,105 to +101,629 | +99,567 to +100,386 |

The surface-read arm brackets the crossings within 96–103 Count.
21 of 80 observations read CURRENT exactly at the landmark.
The other observations keep the overshoot. Cursor-only brackets
span 96–210 Count with 19 of 80 exact observations. The raw
snapshots preserve STATUS, END and MI before and after each
readout. For example, the group 8 sample first reads 24 bytes
past the landmark, with STATUS `160` or `168` and raw DP clear.

The group 8 reads saw two yellow and two clear footprints.
At the first cyan triangle, just one of the two cyan footprints
had changed. The other had changed by the first cyan group.
Subsequent visits show depth changes while the colors stay fixed.
At terminal CURRENT the colors have all been written and raw DP
is still clear. From terminal CURRENT to raw DP, blank takes
+16,877 to +17,153 Count and visible takes +19,350 to +19,704
in the surface-read arm.

The eight surface reads occupy 211–352 Count. The cursor-only
aperture occupies 4–37. At halfline 416, adding surface reads
moves raw DP by +456 to +1,345 Count in blank and +163 to +1,073
in visible. At halfline 192, the cursor-only control reproducibly
spans a much wider range across reciprocal visits. The signed
surface-minus-cursor raw DP bands there are −95,376 to +518 in
blank and −110,601 to +549 in visible. The three sampling
schedules keep their own timing ranges.

On the exact ROM, selected ares v21 `214dd02e` and Mupen64Plus v29
`171dd570` pass completion and surface guards. Both put zero inside
the visible-minus-blank terminal CURRENT and raw DP bands.
In ares, some landmark reads still see the clear color after
the N64 has drawn, and the depth progression differs. Mupen
already sees both cyan footprints at the first cyan landmark
and reports raw DP pending by its terminal landmark read.
Both miss the qualified landmark check.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `10933a46ec5563b2bc85328da7f5bc688be767b774058679c567f220286f9f1e` |
| N64 B | `d84ddc87e9e2f7d0ed77bb03bff279680f6851e4b5a0dc73a395c7635fa20508` |
| ares v21 | `a6973ef6eeba628ee1dd616792cf652b18316a7dd530e190f4f342283836c285` |
| Mupen64Plus v29 | `cc1b44dddea2cf8c95a34d15440766a5e7f29363024bddcf0f1560512bb7028d` |

The archive indexed by the ROM SHA-256 keeps the wire captures,
decoded observations and component receipts.

## Preloaded cache walker addresses

Two independent cold NTSC N64 boots used SummerCart64 direct boot
and libdragon `e356bf3f56f7`. All 768 arms passed on ROM
`e0f9ab668fa72cb40e13453a2f1d4cdea8ed8ab7f471b3bec31118eade1cac2c`.
The walk arena is still at physical `050000`, the PCM source
at `04C040`, and scanout at `026800`, as in `3bb53c5d…`.
The paired four-state loop runs at `80058000` in both schedules.
The templates differ only in the base-register fields of 16 timed
LW instructions. Checksums, endpoints, backing stamps and guards
passed. [Fixture and decoder](memory.md#preloaded-walker-address-control)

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
[Fixture and decoder](memory.md#split-demand-and-return-windows)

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
[Fixture and decoder](memory.md#phase-matched-early-and-late-cache-victim-windows)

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
[Fixture and decoder](memory.md#fixed-admission-cache-history)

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
[Fixture and decoder](memory.md#fixed-admission-third-row-refill)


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
[Fixture and decoder](memory.md#short-spacing-third-row-refill)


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

## VI startup before Stage 1 and at ELF entry

The optional Stage 1 diagnostic build uses libdragon
`e356bf3f56f7` and the original signed development trampoline.
Two independent cold NTSC N64 boots used SummerCart64 direct boot.
A third cold boot used the SummerCart64 bootloader with the same ROM.
The qualified ROM SHA-256 is
`2e103193d813735c35b459014ca2dc16dc8e3bf929c112975bb6a61bca661e80`.
The diagnostic used the FAST startup batch with 859 rows.
[Fixture and decoder](boot.md#observe-the-beginning-of-ipl3)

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

## Force-only blender memory RGB map

Two independent cold NTSC N64 boots with an Expansion Pak and
SummerCart64 direct boot ran standalone ROM
`f1e3eceae822e064dc5e36dbc4978757095b3c4cdcde11140f3febc8e2be8519`
with libdragon `e356bf3f56f7`. Each completed 256 trials.
The three image guards, predecessor witnesses, terminal CURRENT
and IRQ acknowledgments passed. The stored high coverage bit
was set at every covered probe pixel.
[Fixture and decoder](rdp.md#standalone-rgb-carry-map)

All sampled rows in both force-only primitives began with
the same two RGB values for their predecessor mode. The
changes in the table are zero-based pixel offset 4 relative
to the left edge of each primitive. The final two pixels in
each sampled row matched the later value when a change was
present. On flat trials they matched the leading pair.
The reported RGB words exclude the stored coverage bit.

| Predecessor | First two pixels per row | First different pixel, when present | Last two pixels on changed rows |
| --- | --- | --- | --- |
| Image-read, red | `7B40 / 7B40` | `3D00` | `3D00 / 3D00` |
| Image-read, blue | `035E / 035E` | `050E` | `050E / 050E` |
| Image-read off, conditioned | `5414 / 5414` | `2D4A` | `2D4A / 2D4A` |

The first RGB change occurred in both draws in 196 trials on
boot A and 198 on boot B. Every changed trial first differed
at the fifth covered pixel of each primitive, including the
first primitive's added rows. The leading pair recurred in
the second primitive and through the largest 6,144-pixel
prefix. In the red target-switch control with the default
destination and the NOP boundary, all 16 trials showed the
fifth-pixel transition and the same six row-edge pairs in
both primitives. The decoder requires that landmark. The
other controls accept either observed row-edge pattern
and retain the exact readbacks and RGB hashes.

The leading pairs were stable across destination, target
and FullSync choices. Later maps varied. Across the 128
reciprocal FullSync pairs per boot, 48 and 52 pairs changed
the RGB hash in both draws. This comparison includes
the observed variation across repeats. The no-read
predecessor preserved the conditioned leading pair for
both seed values.

Selected Mupen64Plus v29 `171dd570` reproduced the three leading
pairs and kept them through the full covered region of both
primitives. It misses the red control's fifth-pixel transition.
Selected ares v21 `214dd02e` changed the output in all 128
destination pairs and in none of the seed pairs. Both completed
all 256 trials and passed the stored high coverage, predecessor
rendering and guard checks. The original #1161 upper and lower
witnesses remain in their own qualification.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `56121b05860b19b0385c11f2ebfc78c8e171f240b85bf6fc910c3880fcc01cae` |
| N64 B | `23027e18af60fd4adc3c210e6dd2c3a910d57fb7b280ca3040a0ab8ae628b06f` |
| ares v21 | `85042c17afe47faf93c48121393135f04486c5fb55df6e6768a3062cc4ee2f6e` |
| Mupen64Plus v29 | `b169d4a47dbecb6cffbb9e982aeac3d2b2cf070a773cd7c76d34e56ac3cec930` |

The validation archive is indexed by the standalone ROM SHA-256.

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

## Force-blend memory color and first-extension follow-up

On the same NTSC N64 and SummerCart64 direct boot, a scratch
image-read draw was enough to change the later force-only output,
even when the drawing surface was filled between the two draws.
Changing the scratch fill with image-read disabled gave the same
output distribution for both colors. Changing the two sampled
words in the measured surface also gave the same distribution
for both colors. The diagnostic ROM
`105b191448e4b8d9b801e4b93a32dd214fae641a0a589acc2e97738e00591a2b`
recorded 24 trials per condition across cold and warm runs.

Seeding after the measured surface's fill yielded one exact tuple
for each color in all 24 diagnostic trials. The scratch witness
is read after the predecessor's FullSync. The remaining columns
come from the independent measured surface.

| Scratch fill | Scratch witness | Color hash | Upper word | Lower word |
| --- | --- | --- | --- | --- |
| `F801F801` | `7B818381` | `72539045` | `83817B81` | `45414541` |
| `003F003F` | `039F03A1` | `83351E65` | `03A1039F` | `05510551` |

The old #1147 lower word `0B830381` appeared in 24 of 24
diagnostic trials with a full image-read-only predecessor.
That predecessor still produced `73817381` on the second
force-only visit in the 4 MiB-cap batch. #1147 now sets the
blue scratch seed after filling the measured surface, the same
setup as the blue #1161 trial. In a later cold 4 MiB-cap run,
one #1161 blue visit matched the scratch witness and upper color
word with lower word `03A1039F` and hash `F9D93FC5`. The targeted
rerun returned the tuple in the table. Both tests score the exact
seed-dependent upper word and retain the lower word and hash in
the trace.
[Fixture](rdp.md#shade-only-framebuffer-read-and-force-blend-timing)


##### Reciprocal three-region predecessor placement

Both direct cold SummerCart64 boots of
`4b89fb3a384d14b005930aa914e40702866384a346623b26d95361dfbff05552`
passed all 576 version 5 arms. The first boot also passed all 1,152
original version 4 arms. The console was NTSC with Expansion Pak and
four neutral ports. The cold interval was 5.030 seconds on each visit.
The hot subsequent demand was 2 Count throughout both captures.

Both physical orders of the three-region dirty tuple hit actual refill
start separations of 34 and 37 Count. At 37 the available phase-matched
split-minus-same dirty intervals are −1…+1 Count across both orders and
cold boots. At 34 the matched dirty comparison for incoming `0x5BAAF0`
is 0…+1 Count. There is no matched same-region dirty cell for incoming
`0x606AF0` at 34. Across the available four-arm comparisons at 34 and
37, the placement-by-dirty interaction spans −1…+2 Count. Cold
clean demand takes 18–19 Count in those comparisons.

At the early 26–27 Count starts the available matched same-region
dirty witnesses take 25 or 27 Count for the final demand with 18–19
Count clean. The three-region dirty witnesses in those comparisons take
19 Count. The reciprocal 27-Count comparison with incoming
`0x606AF0` gives −6 Count split-minus-same dirty on both boots.
At matched ages of 168 or 173 Count after the primary return, the
available dirty-minus-clean demand comparisons are 0…+1 Count.
The packet and decoder retain unmatched phase cells and both absolute
service times. The 1 MiB regions are physical address groupings.

Default cold startup still reproduces the earlier branch-local #381
regression. It passes on the archived exact main baseline. That
older build stayed on its topic branch. The archive contains
both default transcripts, exact ROM and ELF, raw and decoded packets,
and fully matched timing witnesses at
`Accu64Validation/runs/4b89fb3a384d14b005930aa914e40702866384a346623b26d95361dfbff05552/`.
[Fixture and decoder](memory.md#short-spacing-third-row-refill)


##### Uncached row retouch before the refill pair

Two independent cold direct SummerCart64 boots of
`858698da35a2e3ff7d45c68f0018de64dc5309c95a36b5ded86dd7bbd99fa75f`
passed all 1,056 version 6 arms each. The original NTSC board used
Expansion Pak, four neutral responders and 5.030 seconds off. The
first cold boot also passed the original 1,152-arm sweep and the
576-arm three-region control. The final warm demand took 2 Count
in every visit. AI_LEN read 448 on both sides of the timed pair.
The measured retouch return led the primary issue by 88–261 Count.
The two legacy instruction bodies match the version 5 archive
byte for byte.

The table pools available phase-matched cold-demand comparisons at
actual 34- or 37-Count start separation across both reciprocal address
orders. Signs are split minus same predecessor region.

| Last uncached touch | Clean primary, Count | Dirty primary, Count | Final demand, Count |
| --- | ---: | ---: | ---: |
| Old line | −6…−4 | −4…−2 | −1…+1 |
| Incoming line | −1…+1 | −1…+1 | −1…+1 |
| Unrelated line | −6…−4 | −4…−3 | −1…+1 |

The absolute cold final demand was 18–19 Count at these starts.
At 192 Count, the matched clean primary retains a −5 Count placement
difference with the old or unrelated touch. The matched incoming
touch gives 0 Count for clean and dirty. The final demand differences
remain within one Count. Some dirty combinations lack same-start
matches. The raw rows and the independent primary-return-age matches
retain those apertures and both absolute service times.

The pinned Mupen literal capture opens at AI_LEN 456. Its separate
504-byte PCM and +40 Count submission control opens at 448 and
provides matches at 37 Count. Across the available dirty comparisons
against both physical boots, the primary residual is +2…+7 Count
and the final-demand residual is +6…+8. The phase-control packet
has no matched dirty comparisons at actual 34 Count. The physical
effect varies with the selected uncached access at these addresses.
The measured 1 MiB groups describe placement.

A pilot moved the final Count/LW sequence by 64 bytes and inflated
even the warm demand to 27–30 Count in the short straight-line wait.
The final ROM keeps those instructions and their following fetches
at the legacy addresses. All 1,014 existing full default startup
outcomes match current main `9f74074` in both corrected cold captures.
The sole added startup row is the optional #1362 selection.
The exact base and candidate ROMs, cold transcripts, raw captures,
native component pins and signed comparisons are in
`Accu64Validation/runs/858698da35a2e3ff7d45c68f0018de64dc5309c95a36b5ded86dd7bbd99fa75f/`.
[Fixture and decoder](memory.md#final-uncached-row-touch)

### Paced END trace cache index

#1153's reverse paced visit repeatedly spent about 13,000 Count
in its 498 END issue brackets on a cold seed-1 shuffle. A matched
hardware control put the trial header at cached address `802784FC`,
sharing a data-cache index with the write counter at `807F84F0`.
That placement took 12,636–12,710 Count. Moving the same header to
`802785FC` took 2,087–2,218 Count with the same offer schedule,
pixel and guard checks. The diagnostic ROM SHA-256 was
`dd303bb930e354f6d0851117263f05e11589ea8519f34cb1fc38efe00804cb38`.

The scored build uses the fixed scratch address for the active
trial and copies the trace to its retained allocation after
measurement. This preserves the timing bounds and all raw traces.
[Fixture](rdp.md#cpu-work-at-paced-end-deadlines)

### Batch reruns

#1137 now retries after an aligned busy cursor between the
prologue and `270078`. A replay of the captured `270050/1E8`
sample exercised both calibrated retry outcomes. The scorer
rejected a late retry, invalid status or alignment, the wrong
END and premature MI.DP.

The final ordered cold boot, warm seed-1 shuffle, cold seed-1
shuffle and 4 MiB-cap boot each ran 844 rows with zero
unexpected results. The 4 MiB cap used
the console's installed Expansion Pak with the entry shim
limiting the SDK and stack to base RDRAM. It recorded 21
documented Expansion Pak skips. Targeted reruns of #1147,
#1153 and #1161 matched in both configurations. Both paced
visits in each #1153 run spent 2,490 Count on 498 END writes.

| Boot configuration | ROM SHA-256 |
| --- | --- |
| Ordered cold and warm seed-1 shuffle | `ae75320ec882601f5f9945258260bbd43c57284669d171003cbc4a2528580d21` |
| Seed-1 cold shuffle | `19262fa88b4482dfae5b61cabdf2237dd4e5e5eda7658074a93fd2b1d466b5e6` |
| 4 MiB cap | `a5546922a615d7c531ec2d4af84ed4ea8533b35deb941c8baa3bd168e674ee58` |

All 79 host tests passed.

Raw reports and source snapshots are archived by ROM SHA-256
under `Accu64Validation/runs`.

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
[Boot checks](boot.md#read-the-boot-rows)

An initial #1040 cold capture placed the second Count read in the
next instruction-cache line. The early DMA-idle control's read
bracket spanned 68 Count. With the full probe in one cache line,
the corresponding aperture was 15 Count. #1040 and the #1155
ring restart matched in the cold and warm qualification batches.
[DMEM read fixture](rsp.md#cpu-dmem-read-during-queued-rsp-dma) ·
[Ring restart fixture](rdp.md#drained-whole-command-ring-restart)

The USB `RUN 24`, `RUN 524` and `ALL` round trips completed.
The cold summary and results, timing detail and warm summary
decoded to their USB reports. All 78 host tests passed.
The USB transcript SHA-256 is
`65dafbb3e4bcdb0f2bfa66751b9df56ac1635f3440a7fffdfa2eddd9a3100ecb`.

## Dirty victims with two intervening walker loads

Two independent cold NTSC N64 boots through an EverDrive-64 X7
ran standalone ROM
`3bb53c5d5392368028f6024523a611f0dffd0cfde8775d2047a2c26f744e306e`
with libdragon `e356bf3f56f7`. All 384 arms passed. They used
the same 512-iteration loop at `80000480` with fixed load and
store PCs. Checksums, endpoints, eviction stamps, and final
backing guards passed in all clean and dirty placements.
[Fixture and decoder](memory.md#dirty-victims-with-two-intervening-walker-loads)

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

## Transient AI FIFO phase across VI retraces

Two independent cold NTSC N64 boots through an EverDrive-64 X7
ran standalone ROM
`6feb10fe479704574c4d5f370cc325ccaa0dca15d3b2f75a5a3cafb926654373`
with libdragon `e356bf3f56f7`. All 16 arms passed. Each arm used
the same three private silent PCM descriptors at DACRATE 1520.
Five retraces retained STATUS/LEN/STATUS, raw MI, VI_CURRENT and
the Count aperture. [Fixture and decoder](ai.md#transient-fifo-phase-across-vi-retraces)

Measured first LEN writes were −65,358 to −64,880 Count
from the first retrace in the early arms and
+65,712 to +65,800 in the late arms. The third write was
+180,396 to +180,542 Count from retrace 1. All write brackets
closed within 535 Count of their target. The actual writes and
read apertures are in the archived packets.

Across both orders, the early arms saw BUSY+FULL at retrace 0,
BUSY alone at retraces 1 and 2, and idle at 3 and 4. The late
arms saw idle at 0, BUSY+FULL at 1 and 2, BUSY at 3, and idle
at 4. Raw admission and promotion assertions, foreground
service and ACK preceded their paired retrace samples in all
early arms and followed them in all late arms. The signed ACK
apertures relative to those samples span −81,313 to −20,742
Count in the early arms and +48,960 to +110,366 in the late arms.

| Descriptor order | Retrace 0 | Retrace 1 | Retrace 2 | Retrace 3 | Retrace 4 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Forward | −1,920 | −1,824 | −1,888 to −1,880 | +280 | 0 |
| Reverse | −2,048 | −1,824 to −1,816 | −1,752 | +280 | 0 |

The table reports signed late-minus-early AI_LEN in bytes.
The compared LEN registers can describe different active
descriptors. The paired FIFO flags are kept alongside them.
The N64 service samples at both promotions saw the full new
length, with 8 bytes in the preceding sampler aperture.

| Engine | Admission to first promotion, forward | Admission to first promotion, reverse | First to second promotion |
| --- | ---: | ---: | ---: |
| N64 | 766,467 to 768,180 | 813,275 to 814,487 | 797,192 to 797,283 |
| ares v21 | 767,132 to 768,095 | 813,330 to 815,016 | 797,151 to 797,303 |
| Mupen64Plus v29 | 773,599 to 774,282 | 820,574 to 820,940 | 797,207 to 797,273 |

The timing table uses raw MI.AI edge brackets in Count. The
scored first-promotion windows are 765,000–770,000 Count forward
and 812,000–816,500 in reverse. Later promotion timing, the
residue values and signed magnitudes remain observations.

Selected ares `214dd02e` and Mupen64Plus `171dd570` both pass the
queue, retrace ordering, drain and guard checks. ares overlaps
the physical first-promotion ranges and passes the phase check.
Mupen misses that interval in all eight arms. Relative to the
physical envelopes, it is +5,419 to +7,815 Count later in forward
order and +6,087 to +7,665 later in reverse. Its later promotion
spacing overlaps hardware. At both promotion service samples,
Mupen reads the new length minus eight, while ares and N64
read the full new length.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `be7b19ac7c63b38465506eff9c491aaabd6d921822226c8bf2fbdeedbed938cb` |
| N64 B | `d21a5c10027481ad5dbbe2ab76b3eecb6fbdcbede803826b6311c44bd6a7bf89` |
| ares v21 | `daf884433e53a45531c1a6fb00d15cd0cba5e8466d6ec42d57ea668759331e75` |
| Mupen64Plus v29 | `71497e1638df7fc621bfc069d7449b3951a2ed525623b7d154ceb117f978173b` |

The validation archive is indexed by the standalone ROM SHA-256.

### Opening length and first promotion

Re-decoding the same two X7 packets finds a stable BUSY-only state
with a nonzero LEN in all 16 first post-write samples. Relative to
the first LEN write, the post-write tuples span +2…+194 Count and
the first IRQ-service tuples span +195…+611. On each boot the signed
post-write-minus-service difference is 0 bytes once, +8 bytes six
times and +16 bytes once. First service reads the active descriptor
length minus 16 bytes. First promotion service reads all 2,176 bytes
of the next descriptor. These brackets capture a change in exposed
length between observations.

The archived ares, selected Mupen and detached Mupen packets have
zero post-write-minus-service difference in all eight arms per build.
The combined detached prefill and rounding trial passes the existing
phase bands and matches the first service and first promotion lengths.
Its first post-write length is up to 16 bytes below hardware and raw
first promotion remains +164…+1,452 Count late relative to the first
LEN write. At first promotion the corresponding service apertures
from the first LEN write are disjoint. The signed comparison retains
their beam and Count brackets alongside the lengths.

The original fixture is the independent FIFO baseline. The re-decoded
observations and exact native receipt pins are in
`Accu64Validation/runs/6feb10fe479704574c4d5f370cc325ccaa0dca15d3b2f75a5a3cafb926654373-length-apertures/`.

## VI scanout and the post-END fetch cursor

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`075228d8295d045db91e76368e4e138d89dbf1b8733daba499b9f7d8fd741ef6`
with libdragon `e356bf3f56f7`. All 32 measured arms and four
warmups passed. All four packets agreed on the color and depth
hashes `3F4095F7` and `63A6B4A5`, the four sampled colors and
depths, untouched guards, terminal CURRENT and DP acknowledgment.
[Fixture and decoder](rdp.md#vi-scanout-and-the-post-end-fetch-cursor)

At all three post-END cuts on both boots, END was the offered
address and raw MI.DP was clear. The table compares paired
arms of an identical 17,904-byte list. Positive unread bytes
mean CURRENT was behind in the visible arm.

| Launch halfline | Cut after final END (Count) | Blank unread bytes | Visible unread bytes | Visible minus blank bytes |
| ---: | --- | ---: | ---: | ---: |
| 192 | Immediate | 12,928 | 13,568 | +640 |
| 192 | +65,536 | 11,280 | 12,048 | +768 |
| 192 | +147,456 | 9,472 | 10,400 | +928 |
| 416 | Immediate | 12,928 | 13,328 | +400 |
| 416 | +65,536 | 11,280 | 11,888 | +608 |
| 416 | +147,456 | 9,472 | 10,240 | +768 |

The paired visible-minus-blank offer brackets cover −63 to +67
Count across all 26 writes. On the same clock relative to final
END, the paired delayed read brackets differ by −65 to +67 Count.
CURRENT, END, STATUS, MI and VI_CURRENT are sequential reads. The
full packet preserves their surrounding Count reads and each
individual END write.

| Launch halfline | Final END to terminal CURRENT | Final END to raw DP | Terminal CURRENT to raw DP |
| ---: | ---: | ---: | ---: |
| 192 | +99,355 to +100,746 | +101,726 to +103,075 | +2,270 to +2,498 |
| 416 | +99,941 to +101,017 | +102,413 to +103,265 | +2,203 to +2,523 |

The timing table reports signed visible-minus-blank Count
intervals bracketed by the CPU. The scanout check requires the
delayed cuts to precede raw DP in both modes and retain more unread
bytes with scanout. Final END to terminal CURRENT and final END
to raw DP must both increase. The magnitudes remain measurements.

Selected Mupen64Plus v29 `171dd570` shows CURRENT at END in all
post-END cuts. Selected ares v21 `214dd02e` retains 11,120, 8,912
and 6,624 unread bytes at the three cuts in both modes and at
both launch phases. Both pass the functional check and miss
the paired scanout checks.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `589d1a21549cd94830f496a5740054f61e9409b29c30b09de6da08efc87621f3` |
| N64 B | `bf5760ac400be1733e96990c461fa8280762635571e3288e26a8beb636fc27df` |
| Mupen64Plus | `0436318ea70649ccc4b0c60b326d769825d8b8706d34633c80a18334a677ca1d` |
| ares | `59dd76ff2dbc1c3bf5d1c315c28afb626c222d98bd9e39c4eba0b7448281f2d0` |

The validation archive is indexed by the standalone ROM SHA-256.

## RDP range handoff after upper fetch

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`933b5480ba0cc5a01ef281dd121b93cafe5649ef5a717cd99e31e5a34a5edfdb`
with libdragon `e356bf3f56f7`. All 24 trials passed the
handoff, surface, guard and interrupt checks. The upper list
runs one opaque 304×208 primitive after PipeSync and fetches
eight trailing NOPs. The successor draws a separate 24×8
marker before FullSync. [Fixture and decoder](rdp.md#rsp-range-handoff-after-upper-fetch-with-paint-outstanding)

Across the eight live-wrap trials, the RSP saw CURRENT at the
upper END `0230F8` and STATUS `0E0` or `0E8` before the offer.
After a lower START write, it still saw CURRENT and END
`0230F8` with START_VALID set. After the END write, its snapshot
was START/END/CURRENT `022800/0228B8/022800`, STATUS `1E0`
or `1E8`, with both pending bits clear. The CPU first saw
successor CURRENT at `022800` or `0228A0`, with the old first
row red, its last-row marker still grey, the successor marker
grey and raw MI.DP clear.

The END-only arm also accepted fetch while the old last-row
marker was grey and kept START unchanged. The drained control
verified the old FullSync and ACK before the offer. Its
post-START snapshot was `480` and its post-END snapshot `1A8`
with CURRENT at the lower START. Both controls reached the
same final color hash `5DBAE145`, red and blue markers,
terminal CURRENT and fresh raw DP as the live wrap.

| Arm | Offer to first successor CURRENT | Offer to old last-row pixel | Offer to successor pixel | Offer to raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Live wrap | −501 to +501 | +264,033 to +265,540 | +265,181 to +266,652 | +265,354 to +266,880 |
| Drained wrap | −459 to +218 | −1,524 to −579 | +655 to +1,428 | +671 to +1,659 |
| Live END-only | −302 to +363 | +264,389 to +265,355 | +265,518 to +266,643 | +265,674 to +266,870 |

Values are signed Count bounds from CPU sampling apertures.
Intervals that straddle zero have overlapping offer and first
cursor samples. The ordering check uses the RSP snapshots
and requires an early observed successor cursor and old marker
still grey in the live arms. Numeric timing remains telemetry.
The #1151 wrap holds both pending bits while upper command
bytes remain unread. This fixture starts its offer at upper END.
[Related #1151 qualification](qualification.md#graphics-renderer-tail-timing)

Selected ares `214dd02e` and Mupen64Plus `171dd570` complete
all 12 arms and match all terminal surfaces. ares live wrap
keeps CURRENT at upper END with STATUS `7E8` after the END offer
and admits the lower range +140,579 to +141,241 Count later.
Selected Mupen64Plus admits it promptly and exposes both old
markers as red before the offer.

The exact opt-in retained core `461665ae` with Angrylion
`5b1d4a41` first shows lower CURRENT `022800`. At cutoff,
it republishes old CURRENT `0230F8`, STATUS `0A8`, with
the lower marker grey and no raw DP. Controls after that arm
are unobserved. A source-matched paint-owner rebuild
`7f17e4ae` gives a byte-identical packet with its switch off.
Switch on keeps the old CURRENT and both pending bits with
STATUS `6A8`, then completes all 12 arms. Live wrap
admission is +143,378 to +144,313 Count from offer and the
old framebuffer was already published at offer in this build.
The switch repairs eventual service and leaves the physical
early-admission witness unmet.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `a3fa3944bb994df1f2714fbef65259903c2bd8dbf209a5436cb0d8541ce7bd0f` |
| N64 B | `8f49abd2e5f1aa356c8738aa7d91a65643f50c5e56e40e4d690ad29d304ed564` |
| ares | `de2644e6c0358d09c1031ad4c080ca1f19fa2f1a25133474037178da4bb5ff49` |
| Mupen64Plus | `b9ab3c78be9fb090f59b778a74bdcdbb741f2d66ccd9785dfcd94436fc5fee32` |
| Retained and source-matched switch-off | `7023e55a4ba796ec48b6ce0363d3928b9f4952004e49cebd5a0d6d0304b84890` |
| Source-matched switch-on | `e3f0e23279fad6fbf048a52ddf4182c159489bfb479fc729970a13f6f72d40cf` |

The validation archive is indexed by the standalone ROM SHA-256.

## Full and compact DMA geometry and RDRAM timing contrasts

#854–857 use 64 rows in Expansion Pak mode, with the CPU read buffer
at `0x626E40`, VI scanout at `0x627E40`, and DMA source at
`0x64F000`. This translates every original fixture address by 4 MiB.
The four NTSC timing scores stayed within the original bands. All
16 trials drained at `0x6CDE08` with the expected final IMEM payload.
The 4 MiB cap uses the original addresses and 40 rows, with a terminal
cursor of `0x29DEC8`. It retains the same 12,000-Count measurement window.

| Beam score, twice the median | Original 64-row layout | Expansion Pak layout |
| --- | ---: | ---: |
| #854, visible CPU loads | 716 | 715 |
| #855, blanking CPU loads | 780 | 778 |
| #856, visible DMA bytes | 78,608 | 79,120 |
| #857, blanking DMA bytes | 100,544 | 100,800 |

In a matched Expansion Pak boot, #1023 and #1047 used the same SP
source, RDP list and beam phase. Changing the CPU read address from
`0x1A5840` to `0x335840` changed the loaded-minus-idle CPU result
from −115 to −113 reads to −220 to −219 reads across four pairs. The
original fixture recorded −218 to −216. The paired DMA byte differences
remained inside the same band. Changing the CPU address alone is enough
to recover the original CPU contrast despite the other fixtures moving.

#1133 restores the original lower opaque layout at `0x0D6800` and
its original bands. #1160 holds the upper layout and trial matrix fixed
and moves the lower layout up one MiB. With 16 rows, moving only the
color surface to the upper layout changed CURRENT-at-END by −18,616 to
−18,519 Count in #1133 and −1,509 to −1,394 Count in #1160 on the same
boot. In #1160 the lower Z surface spans 2 MiB. Earlier controls with
lower bases `0x1A6800` and `0x1C6800`, where Z stays below 2 MiB,
produced roughly −35,000 Count for the same contrast. In the matched
boot, disabling Z compare and update reduced the color-only contrast
to −465 through −345 Count across the two layouts with image reads
still enabled. With image reads disabled and Z enabled, the difference
between layouts remained about 11,000 Count. The individual RDRAM bank
contributions remain undetermined.

The #380 early arm still starts at half-line 516. In the earlier
relocated-layout run at 518, a slower first DP completion left the
slot occupied 371–448 Count into the second retrace. Advancing the
offer by one line restores the early-arm ordering. The inside and
boundary arms retain their original scheduling.

The Expansion Pak holdout ROM
`31aa7631925875b5dba5d66a87602fa3331e6d3fa605d9adda7bd7622852668a`
completed the 825-row cold batch on the original NTSC N64. Only the
known EverDrive boot VI-format result #139 differed. For #1155, storing
the trace after polling recovered the clear sample on the fast successor
list. The successor END-to-DP brackets were +130 to +156 Count inside the
existing +88 to +224 bounds. Both #1155 and #1039 passed USB reruns.

The 4 MiB-capped holdout showed a later next-list FullSync in #380.
Across its twelve rendering trials, next END to raw MI.DP was +11,345 to
+11,529 Count. The Expansion Pak holdout recorded +9,389 to +9,583.
The capped samples preserved the expected retrace selection, DP and VI
ordering, ACK and pixel values. The timing ceiling rises from 11,500 to
11,600 Count to include the capped observation. Comparing the boot-loaded
ELF segments before and after the update found only the changed immediate
in that timing check, at `0x8003E364`.

The final 4 MiB-capped ROM
`8da5829e382d6e025c869b25831e950dcbbf005209cbb479d60cf9ae545a542c`
completed the full cold batch and the #380 USB reruns with #139 as the
only difference. The cap used the original NTSC board with an Expansion
Pak installed. The corresponding default ROM is
`08ad40900f8302ced3edda0ad4831104f565704f9508d8164ecf760dca6606fd`.

### Matched Expansion Pak contention and retrace placements

The focused NTSC probe ROM
`621e881ae5b725f253c9a8dbd0755f4c5573247089265cae17468893614ec52e`
compared #1047 at the original physical layout and with each address
raised by 4 MiB. The CPU read buffer moved from `0x335840` to
`0x735840`, the SP source from `0x24F0E8` to `0x64F0E8`, the
RDP list from `0x319D80` to `0x719D80`, and its color surface from
`0x2F4580` to `0x6F4580`. Both placements recorded −218 CPU reads
in all four paired windows, with median DMA contrasts of −24,944 and
−25,116 bytes respectively. The original timing checks passed in both.

On the same ROM, the #380 early arm passed at half-line 518 at the
original and current layouts and with either layout raised by 4 MiB.
The arm's END-to-FullSync bracket was +8,850 to +8,983 Count across
those visits. Moving only the color image to `0x2F4580` while keeping
the list at `0x21C9D0` did affect a different part of #380. In the
active-prior trials, prior END to DP increased from +9,592–11,191 to
+11,642–12,030 Count. The early receive arm still passed. This isolates
a color-placement effect in the active-prior workload. The cause of
the previously observed cold early-arm delay remains open.

The two full-suite ROMs restoring 518 were built and their console
jobs were withdrawn before boot. The focused traces, source snapshots,
and pending holdout ROMs are archived under the probe ROM hash.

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

## Closed-aperture D-cache traversal with silent AI

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`18a552d11870f8848f7ffd074b4a54b4b2b0f1ada8803f4bda4aefec2cd33d9e`
built with libdragon `e356bf3f56f7`. Both passed all 64 arms,
their warmup walks, endpoint and checksum checks, and complete
uncached readback and guard checks. Each active descriptor
drained before the next trial. [Fixture and decoder](memory.md#weighted-walk-with-a-closed-horizontal-aperture-and-silent-ai)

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

## Fixed-address SP DMA row geometry

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`f7dbcab9cc7cf65dd8710dcb5f049c01f767cd284dc9d4604cbdfdb51e091199`
built with libdragon `e356bf3f56f7`. Both passed all 64 functional
and timing trials. The input and the 2 KiB-aligned source at
`022000`, IMEM start `1000`, and queued DMEM `0000` → RDRAM
`021008` match the address-rewrite fixture's DMEM control.
[Fixture and decoder](rsp.md#fixed-address-timing-across-incoming-imem-row-geometries)

Intervals are release to sampled CP0 Cause.IP2, in Count, pooled
over both boots. The RSP executes a common BREAK after BUSY clears.

| Rows × bytes | Cause only, read | Cause only, queued | Status and Cause, read | Status and Cause, queued |
| --- | ---: | ---: | ---: | ---: |
| 256 × 8 | 2,343–2,507 | 2,385–2,413 | 2,504–2,665 | 2,465–2,585 |
| 32 × 64 | 336–385 | 336–364 | 368–462 | 393–490 |
| 4 × 512 | 273–301 | 287–344 | 310–541 | 328–412 |
| 1 × 2,048 | 273–330 | 287–344 | 310–429 | 328–425 |

Within matched visits, 256×8 minus 1×2,048 spans +2,013 to
+2,355 Count across queue and observer choices. The 32×64
Cause-only contrasts span +6 to +110 Count. The 4×512 and
1×2,048 differences overlap zero. The decoder applies the
rounded timing bounds only to 256×8 and its contrast with
1×2,048. These observations include RSP polling and completion
publication.

For 256×8, status polling minus Cause-only is +35 to +255
Count for the read-only arm and +53 to +187 for the queued arm.
Queued minus read-only overlaps zero with both samplers over
the two boots. The CPU observed BUSY in all 64 status-polling
trials and FULL in every queued trial. It bracketed BUSY clear
before IP2 in 62 of those 64 trials, spanning +2,484 to +2,629
Count for 256×8 read-only and +2,444 to +2,574 with the queued
write. Both boots verify the RSP's BUSY/FULL and active primary
cursors, exact terminal payload and cursors, BREAK and ACK.

Selected ares `61d2149d` passes the functional checks and
fails the timing gate. Its 256×8 release-to-IP2 range is
+368 to +453 Count, and the matched 256×8 minus 1×2,048 gap is
+120 to +270. Selected Mupen64Plus v28 `6a72aebb` matches
terminal data, cursors and IRQ/ACK, while the RSP and CPU
samples miss BUSY/FULL and the first Cause sample already
sees IP2. The previous address-rewrite cartridge rebuilds
byte-for-byte and retains its separate score.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `603ace30cccbd1533c47aad711d9348e2a3ace50a0b59fe9f27874bfbe23ad71` |
| N64 B | `0e4d9466e13279ca515dde8bc45a984825ca4bc5e4f5802b72ee7e32cddb22fa` |
| ares | `ac0ff8ac06bb1122cb9c956030accd4404b6e8f6932b99a3786f1bdb271bae10` |
| Mupen64Plus | `27e989e3f436d7495030581b3f4eefe938866d55e85c160f56841adafe0dd0c1` |

The validation archive is indexed by the standalone ROM SHA-256.

## CPU-primary IMEM DMA with an incoming DMEM successor

Standalone ROM
`7bf42d4d12cc9e8ff6ebc0e9ac3cf649127d09feb3ff67877523cf66ecf185f1`
passed all 32 functional arms on each of two direct SC64 NTSC cold
boots with Expansion Pak and four neutral ports. Every queued arm
observed BUSY before the offer and BUSY plus FULL after it. The
queued DMEM payload and guards pass and both terminal LEN aliases
read `01000FF8`; the primary-only controls read `00000FF8`.
The two quickest loaded cases sampled the primary's endpoint in
the later post-offer MFC0 fields on both cold boots, while the
earlier status and flags still showed FULL and BUSY. The raw
sequential observations retain that aperture.

| CPU primary rows × bytes | N64 queued BREAK from release, Cause-only | N64 queued LW interval | ares queued LW interval | Mupen queued LW interval |
| --- | ---: | ---: | ---: | ---: |
| 256 × 8 | +2,359…+2,408 | 2,327–2,369 | 388–393 | 167–199 |
| 32 × 64 | +299…+390 | 266–284 | 218–220 | 176–199 |
| 4 × 512 | +235…+319 | 191–205 | 177–199 | 175–199 |
| 1 × 2,048 | +235…+317 | 191–205 | 118–140 | 176–199 |

Timings are CPU Count. The LW sampler records status separately
after the read. A BREAK already pending at its first Cause sample
has a wider aperture. Pinned ares `d8fd6432` passes the functional
checks. Pinned Mupen source `399d537a` copies both payloads with
the correct terminal cursors and BREAK/ACK. It misses FULL on
every queued offer and retains the primary LEN aliases in all 16
queued arms. Its pre-offer cursor is already at the primary
endpoint while BUSY remains set. This result applies to the
authored geometries, with the longer wrapping CPU and RSP primary
fixtures remaining independent. The archive indexed by ROM hash
retains matched and absolute timings, raw captures and loaded
component pins.
The exact repeat of candidate `3dd4b37` matches all 872 default
outcomes on both current main `dcf9a6f` boots. The first candidate
boot captured the documented #1144 mixed END/CURRENT/STATUS
`270318/270310/062` at the immediate aperture. The held sample
reached `270318/270318/062` and FullSync completed. All four
transcripts remain in the archive. Default ROM bytes differ only
in the displayed revision and header checksum.
[Fixture and decoder](rsp.md#cpu-owned-imem-primary-with-an-incoming-dmem-successor)


## Incoming SP DMA address staging while FULL

Standalone ROM
`15db8fcefeab29701fd460cc291ded8bcf642075654e4e0a886d20b540852d98`
passed all 12 arms on each of two direct SC64 NTSC cold boots
with Expansion Pak and four neutral ports, after 5.029 and
5.030 seconds off. All arms saw FULL/BUSY `1/1` both before and
after the rewrite slots. The original 64-byte transfer finished at
MEM/DRAM `03A0/021100` with both LEN aliases `00000FF8`. After BREAK
and ACK, an eight-byte LEN-only read reused the original pair
and finished at `0368/0210C8`. Both 64-byte windows were checked
before and after reuse. The third window and all guards stayed
unchanged. The observations allow either ignoring the address
writes during FULL or restoring the original pair before reuse.

| Selected engine | FIFO observation | Address-only and third-RD_LEN arms |
| --- | --- | --- |
| ares | FULL/BUSY `1/1` through both cuts | Redirects the accepted 64 bytes and the later eight-byte reload in all eight rewrite arms |
| Mupen64Plus | Primary cursor already at its endpoint at the offer, with FULL clear | Reload uses the third pair in all eight rewrite arms. A third LEN write also copies its own eight bytes in all four third-LEN arms |

The selected lock is
`2dd52e38b8ea9ece7f3542ffbfdfdbd446ee41fd5442c9355602fd9557e17bcf`.
The compact test confirms the original direct-SC64 lab witness
(`52aea5f9…`) with a shorter CPU primary. The lab's detached
Mupen forwarding trial preserves the original 64-byte transfer
on the longer wrapping geometry. Its later staged reuse is a
separate check. The detached replay of the compact case
retains the selected Mupen failure pattern.

Across the two compact console boots, the uncached LW aperture
took 2,313–2,385 Count and Cause-only release-to-IP2 brackets
span +2,353…+2,526. LEN-only reload brackets took 89–130 Count.
These timings and the paired signed differences do not affect
the functional score.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `3747bc3432fcea18a08656c5a1e39dc5838fde17e56fc51e6fad734c26701fc0` |
| N64 B | `9ddb35ee095808d939c41b211d985fb065318097467671bf58d014468cd95351` |
| ares | `a3ac5617d30c34c623084e941b04028c573de0e3a97d71f75a63be484fba9816` |
| Mupen64Plus | `fbed59e76018cf71c109ea76261524b732e821fbb6556c41e236d19db447f596` |

The validation archive indexed by ROM SHA-256 retains both
cold wires, the original lab provenance, the native captures
and exact component pins. Drained address staging and queued
outgoing WR_LEN retain their independent tests.
The full default cold suite matched all 872 outcomes on
candidate `030be48` and the exact repeat of main `380d1c6`.
Main's first boot hit the existing #1144 mixed-aperture result
`270318/270310/062` for END/CURRENT/STATUS. The held sample
reached `270318/270318/062` and FullSync completed. All three
transcripts remain in the archive. The default ROMs differ
only in the displayed revision and header checksum. The
earlier standalone CPU-primary queue retains identical loadable
ELF segments and its two archived packets decode identically.

[Fixture and decoder](rsp.md#incoming-sp-dma-addresses-while-full)


## Queued SP DMA address rewrites

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`70394b1ef6e39bc86db5e354f3ca4d9e871b3eaca0d664a5e3066338fb7fc2e8`
built with libdragon `e356bf3f56f7`. Each boot ran both bank
directions and all four rewrite modes twice, with reciprocal
visit order. [Fixture and decoder](rsp.md#address-writes-while-an-outgoing-dma-waits-in-the-fifo)

In all 32 trials, RSP BUSY/FULL was `10` before the outgoing
`WR_LEN` offer, `11` after the offer, and `11` after the rewrites.
The RSP continued to read the primary IMEM/DRAM cursors while
the queued write waited. The CPU also caught BUSY/FULL across
both unchanged destination pairs in every trial.

| Rewrite after WR_LEN | N64 source | N64 destination | Selected ares source | Selected ares destination |
| --- | --- | --- | --- | --- |
| Neither | Offered | Offered | Offered | Offered |
| MEM only | Offered | Offered | Rewritten | Offered |
| DRAM only | Offered | Offered | Offered | Rewritten |
| Both | Offered | Offered | Rewritten | Rewritten |

The physical DMEM-source arms wrote `D0234567 D089ABCD` and the
IMEM-source arms wrote `1F234567 1F89ABCD`. Both wrote at `021008`.
The rewrite destination at `021808` retained its guards and
sentinels. Post-drain local cursors were `0008` and `1000`
respectively, DRAM was `021010`, and both LENs were `00000FF8`.
Both boots verified the entire primary IMEM result and guard
ranges. Raw MI.SP remained clear at drain and asserted only
after the CPU released the separate BREAK gate. ACK cleared it.

The CPU snapshots after the drain signal spanned +2,530 to +3,087
Count from release across both boots. The aperture includes CPU
polling and the sequential MMIO reads. No exact Count window is
scored.

Selected ares `61d2149d` has the same RSP FIFO state transitions
in all 16 trials. Its four unchanged controls pass. The 12
rewrite trials use the rewritten fields and fail the corresponding
payload, destination or cursor checks. Selected Mupen64Plus v28
`6a72aebb` matches the final words, addresses, guards, and BREAK
in all 16 trials. Its RSP snapshots see BUSY/FULL clear throughout
and the primary cursor already drained, so they give no queued
address-rewrite witness. The cartridge qualifies one eight-byte
RSP-issued successor behind the tested incoming IMEM geometry.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `fc8b662a35e6088bfa80f021fd9c9cd7520501ed89e59c0383f5848898789d96` |
| N64 B | `ef1c5c69287a0ca359345196557ce10fbf52da1bbc02de0af1451572e2ae1b0f` |
| ares | `a8c50a5ef80dedd775cda21640b9aed085013cedc8b4e097d5840352428dfe01` |
| Mupen64Plus | `75c10faa6679921b18e8d2c76d47b4918198c5cc6ee6996a3e8d07420f8374eb` |

The validation archive is indexed by the standalone ROM SHA-256.

## CPU timing of AI register reads

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`5450a8925be46bf644575ddfc0a90c01627d5aefa6d908dd26a433833b7797c7`
built with libdragon `e356bf3f56f7`. Both passed all 576
instruction and readback trials per boot plus device, PCM guard,
drain and ACK checks. Active sweeps captured a 24–32 byte LEN
decrement. VI format and CPU interrupt delivery stayed disabled
for each measured sweep. [Fixture and decoder](ai.md#cpu-timing-of-ai-register-reads)

Values are CP0 Count ticks to the first stamp after the producer.
The signed columns subtract the ALU from the corresponding read
within a trial. Each boot and state contributes 64 paired samples.

| Engine and AI state | ALU | AI_LEN | AI_STATUS | AI_LEN minus ALU | AI_STATUS minus ALU |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 disabled-empty | 1 | 11–12 | 11–12 | +10 to +11 | +10 to +11 |
| N64 enabled-empty | 1 | 11–14 | 11–12 | +10 to +13 | +10 to +11 |
| N64 enabled-active | 1 | 11–12 | 11–12 | +10 to +11 | +10 to +11 |
| ares, all three | 1 | 11 | 11 | +10 | +10 |
| Mupen64Plus v28, all three | 1 | 1 | 1 | +0 | +0 |

One of 128 enabled-empty AI_LEN reads took 14 Count. All
others took 11–12 Count. The dependent-consumer stamp added
one Count in every arm on both boots and both emulators.

Selected ares `61d2149d` and Mupen64Plus `6a72aebb` both pass
the device and instruction checks. ares passes the per-visit
median timing check at the low edge of the physical band.
Mupen64Plus misses the paired +10 to +11 Count band for both
registers in all states.

The separate qualified RI/VI matrix ROM
`f38331a5344e43b105be409c7a4870bbd1dda40d9b0039dee02c6233836be7e6`
provides an archived cross-check. Before branch demand, 394 of
416 N64 enabled-empty AI_LEN brackets took 11–12 Count.
Twenty-one took 13 and one took 14. All 96 enabled-active
brackets took 11–12 Count. Selected ares took 11 and selected
Mupen64Plus took 1 in every pre-demand bracket. The archived
extraction uses the Count stamps surrounding the AI_LEN load
before the branch, separately from the branch refill interval.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `b431f8b5f12e742f3b8fb8b475f1ee5d58dc83d3f3724cf1554b8ef3e7b384bc` |
| N64 B | `f12f833355ec15a868c356bfa9230f37ab489d2dcf6c2feb1d1d21efc97070d0` |
| ares | `1ebb5ac3b3abd926d5fa391b3e5374b15454eaec5b28376a693c63c296dc0972` |
| Mupen64Plus | `f4db5833f9e1b5d4366f36104dba96e8cb51c6b87a5aed93af5e827e46eb5624` |

The validation archive is indexed by the standalone ROM SHA-256.
It includes the extraction from the earlier cartridge.

## Width-one 4 KiB LoadBlock holdout

Two independent cold NTSC N64 boots with EverDrive-64 X7 ran
standalone ROM `baf677c9c0e8081417609d9e45bb9f35ca58d765bf17e51c445b4aa3793edaba`.
All 96 trials passed full-TMEM COPY readback, source and frame
guards, DPC terminal states and ACKs. The aligned source
was `028800`. The shifted source was `028FC8`, with its first
2 KiB boundary 56 bytes into the transfer.
[Fixture and decoder](rdp.md#width-one-4-kib-loadblock-holdout)

The timed list contains 16 LoadSync pairs. The load arm puts one
LoadBlock after each LoadSync. The control uses a NOP there.
Count brackets are relative to each list's END store. The
dependent COPY runs as a separate list after raw DP and ACK.

| Bytes, DXT, source | Load CURRENT=END | Load raw DP | CURRENT load−sync | Raw DP load−sync | Load TMEM count |
| --- | ---: | ---: | ---: | ---: | ---: |
| 2048, 256, aligned | +4,668 to +4,829 | +10,887 to +10,997 | +4,410 to +4,662 | +10,355 to +10,549 | 13,376–13,460 |
| 2048, 256, crossing | +4,799 to +4,959 | +11,130 to +11,351 | +4,545 to +4,792 | +10,606 to +10,904 | 13,522–13,786 |
| 4096, 128, aligned | +9,175 to +9,408 | +21,073 to +21,430 | +8,932 to +9,224 | +20,556 to +20,966 | 26,902–27,296 |
| 4096, 128, crossing | +9,230 to +9,437 | +21,348 to +21,600 | +8,918 to +9,271 | +20,830 to +21,152 | 27,208–27,506 |
| 4096, 256, aligned | +9,178 to +9,366 | +21,116 to +21,436 | +8,935 to +9,199 | +20,599 to +20,985 | 26,958–27,270 |
| 4096, 256, crossing | +9,299 to +9,456 | +21,355 to +21,645 | +9,056 to +9,278 | +20,838 to +21,198 | 27,230–27,512 |

Matched load-arm contrasts by pass retain the observation aperture.

| Contrast | CURRENT delta | Raw DP delta |
| --- | ---: | ---: |
| 2048-dxt256 crossing-minus-aligned | -27 to +244 | +143 to +443 |
| 4096-dxt128 crossing-minus-aligned | -105 to +203 | +37 to +368 |
| 4096-dxt256 crossing-minus-aligned | -15 to +205 | +67 to +317 |
| 4k-minus-2k-at-dxt256 aligned | +4,350 to +4,653 | +10,133 to +10,528 |
| dxt256-minus-dxt128-at-4k aligned | -175 to +113 | -113 to +143 |
| 4k-minus-2k-at-dxt256 crossing | +4,394 to +4,657 | +10,153 to +10,418 |
| dxt256-minus-dxt128-at-4k crossing | -105 to +154 | -129 to +162 |

The 2 KiB aligned control overlaps #1129's original raw-DP band.
The 4 KiB DXT pair overlaps zero in both source placements.
The shifted layout adds raw-DP time at both DXT values.
Timing checks use rounded per-size bands for the load-minus-sync
contrasts. The DXT and placement differences remain measurements.

Selected ares `61d2149d` and Mupen `6a72aebb` pass the full
readback and DPC checks. Both report zero TMEM counter increment
and matched timing contrasts that span zero. All 4 KiB load
arms return raw DP within 159 Count of the END store.

| Capture | Packet SHA-256 |
| --- | --- |
| N64 A | `f93108b8cc3de9bbbc0a90460b6e39c6cc278c106eb56d8ff7d49279fcfb6b88` |
| N64 B | `4fb68446ef4a13cd056bdd1da7905da4ea1377deb19e6ff6a9e350e56fae0f09` |
| ares | `c84857d775b9b6f15f8f681bac41fd3fda3f0725e26e786abb86c65ac2d946d1` |
| Mupen | `8f4921481855206561588cec23a2c33b60a2bfca0f50393ee9ec25cbc1356b9f` |

The standalone ROM SHA-256 indexes both cold USB packets,
the selected engine receipts and the signed decoded results.

## Tagged TMEM readback after 4-bit LoadTile

Two independent cold NTSC N64 boots with EverDrive-64 X7 ran the
same standalone ROM, SHA-256 `182dbeeac39c62a1eb1014b8ea8104ea73fb69e4ffbf5c175c512e401938cf87`.
Both boots completed all 14 trials with identical full TMEM
readbacks. The upload and fresh COPY each reached their own END,
raised raw MI.DP and cleared it on ACK. The RDRAM source and
framebuffer guards were intact.
[Fixture and decoder](rdp.md#tagged-tmem-readback-after-4-bit-loadtile)

The seed-only controls retain all 2,048 primer tags. The
8- and 16-bit loads each replace 16 halfwords. Every 4-bit trial
replaces 28 halfwords, independent of the seed. Its four nominal
qwords match the 8-bit control, including the 64-byte source
stride and the swapped halfword pairs on odd rows. The following
three qwords are the last nominal qword rotated left by one,
two and three bytes in readback order. The 4-bit origin arm
changes TMEM qwords 0–6. At T=1 and TMEM qword 8 it changes
qwords 8–14. Both neighbors and all other tags survive.

| 4-bit case | Last nominal qword | Following qwords, in order |
| --- | --- | --- |
| Origin | `A077 A2C1 ABE3 AE2D` | `77A2 C1AB E3AE 2DA0` · `A2C1 ABE3 AE2D A077` · `C1AB E3AE 2DA0 77A2` |
| Offset | `A523 A76D A9B7 AC01` | `23A7 6DA9 B7AC 01A5` · `A76D A9B7 AC01 A523` · `6DA9 B7AC 01A5 23A7` |

The intervals below are signed Count from each phase's END
store. Upload timing covers the full seed-plus-probe range.

| Mode | Upload CURRENT=END | Upload raw DP | COPY CURRENT=END | COPY raw DP |
| --- | ---: | ---: | ---: | ---: |
| seed | -76 to +144 | +1,673 to +1,803 | -26 to +74 | +1,264 to +1,310 |
| rgba16-origin | +43 to +101 | +1,829 to +1,879 | -25 to +73 | +1,265 to +1,309 |
| rgba8-origin | -42 to +107 | +1,824 to +1,885 | -31 to +92 | +1,281 to +1,343 |
| rgba16-offset | -43 to +107 | +1,808 to +1,857 | -31 to +92 | +1,295 to +1,371 |
| rgba8-offset | -45 to +162 | +1,808 to +1,856 | -31 to +92 | +1,295 to +1,371 |
| four-origin | -43 to +107 | +1,808 to +1,871 | -32 to +93 | +1,292 to +1,343 |
| four-offset | -42 to +107 | +1,836 to +1,885 | -32 to +93 | +1,266 to +1,343 |

Selected ares `61d2149d` and Mupen `6a72aebb` match all ten
seed, 8-bit and 16-bit surfaces. Both raise the upload DP on
the first 4-bit trial and fail to complete the follow-up COPY.
Rebuilding the ares Vulkan object with the diagnostic flag
off reproduces the selected packet byte for byte. With only
the typed crash notification suppressed, both DPC ranges
retire in all 14 trials and each 4-bit readback retains all
2,048 original tags. This passes the completion check and
fails the silicon-qualified texture-content check.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `9e7a7ed191f3c12eacba6458362048cc64c94a33b531347fd020a76f8bb4a826` |
| N64 B | `8da0835d4376e3eb45929c09b6dc9960b424521c8f4ac727f6a4d3aae616bc8f` |
| ares | `fae41033404fb591079b641784eb9e8ab7b24be2d5d96a80d2d80064311ba7a0` |
| Mupen | `5ca7981b1cbb4dd274f601c85d9bd0eccc1177cfd18f0082e9a8f7f46c039c02` |
| diagnostic off | `fae41033404fb591079b641784eb9e8ab7b24be2d5d96a80d2d80064311ba7a0` |
| diagnostic on | `1684630790b9d1ffd86a8ea2efc347dc0f6c204eaace7c91c9c5991f489dd710` |

The exact cartridge, raw packets and diagnostic build
provenance are indexed by the standalone ROM SHA-256.

## YUV4 LoadTile with reversed T

ROM `bf4988998f7204d4fd02bc38c755cee8c6a971fdf541b7b4b1ad4af0208a045a`
completed all six trials on each of two cold direct SummerCart64
NTSC boots with Expansion Pak and four neutral ports. The original
tagged LoadTile cartridge keeps its exact loadable image.

| Target | Changed TMEM halfwords | DPC TMEM counter change | Probe END to raw MI.DP (Count) |
| --- | ---: | ---: | ---: |
| Equal-width NOP | 0 | 0 | +204…+232 |
| Legal RGBA16 | 16 | 4 | +276…+331 |
| YUV4 reversed T | 0 | 0 | +219…+261 |

All probe ranges paint the trailing marker and settle at END
with status `080`. All prime, probe and COPY ranges raise raw DP
and clear it on ACK. Both source and surface guards pass. These
effects qualify the authored setup and suffix. The #1122
history-dependent LoadTile test remains independent.

Pinned ares `d8fd6432` passes all six functional trials. Pinned
Mupen source `399d537a` completes all phases of both controls.
The reversed-T range reaches END, paints the correct marker,
and raises and clears MI.DP. Its new COPY range stays at START
with status `0A8` and raw MI.DP clear through the 80 ms timeout.
That leaves its tag readback unavailable. The earlier research
ROM qualifies the isolated probe and marker without this
additional tagged COPY phase. The archive retains both comparisons,
exact loaded components, raw packets and separate phase timings.
The initial cold main `f019002` and exact repeat of candidate
`9cc0759` match all 872 default outcomes. The first candidate run
flagged a P2 reply or presence mismatch in #539. A main repeat
captured the documented #1144 mixed snapshot. All four transcripts
are retained. The default ROMs differ only in the displayed revision
and header checksum. The existing scoring bounds stay in effect.
A later same-binary Angrylion diagnostic tested the empty-row
guard against this exact ROM. With the guard off, the native
packet is byte-identical to the selected failure. With it on,
all six trials pass, the first four trial records are byte-identical
to guard-off, and the reversed-T arms each retain all 2,048 tags.
The detached comparison is under the ROM hash with suffix
`-empty-rows-ab` in the validation archive.
[Fixture and decoder](rdp.md#yuv4-loadtile-with-reversed-t)

## 4-bit LoadTile around a draw burst

Each of the four independently authored cartridges was run on two
cold NTSC N64 EverDrive-64 X7 boots. Both 4-bit streams and both
RGBA16 controls completed the full 928-byte extended range, painted
the burst and tail, and raised raw MI.DP. After ACK the fresh 56-byte
range painted its own marker and raised a second raw DP. Sources
and framebuffer guards were intact on all eight captures.
[Fixture and decoder](rdp.md#4-bit-loadtile-around-a-draw-burst)

All extended ranges settled at CURRENT=END and STATUS `080`.
The same is true of the new successor. Red prefix readback
appeared by the early sample on hardware. The decoder retains
that timing sample and checks the marker by the settled window.
Timing brackets below use the actual END store as origin. The
decoder retains separate fetch and interrupt apertures.

| Load and placement | Extended CURRENT=END | Extended raw DP | Fresh raw DP |
| --- | ---: | ---: | ---: |
| legal-front | +71,899 to +72,367 | +100,777 to +101,191 | +30 to +648 |
| legal-back | +80,435 to +81,040 | +105,366 to +105,815 | +31 to +647 |
| four-front | +71,814 to +72,384 | +100,735 to +101,122 | +30 to +648 |
| four-back | +80,332 to +80,974 | +105,369 to +105,820 | +31 to +648 |

The signed 4-bit-minus-RGBA16 raw-DP brackets across the
corresponding cold runs were
-456 to +345 Count for front.
-446 to +454 Count for back.

Selected ares `61d2149d` and Mupen `6a72aebb`
both completed the RGBA16 controls. For the 4-bit cases, the
settled values below give the CURRENT offset from that
range's submitted START, STATUS, and the raw MI.DP bit.

| Engine and load location | Extended | Successor |
| --- | --- | --- |
| ares four-front | +170 / 168 / 00 | +1B0 / 768 / 00 |
| ares four-back | +3A0 / 0E0 / 20 | +0 / 0E0 / 00 |
| Mupen four-front | +3A0 / 080 / 20 | +0 / 0A8 / 00 |
| Mupen four-back | +3A0 / 080 / 20 | +0 / 0A8 / 00 |

Only the silicon results set the completion check. The
probe measures command progression and fresh interrupt
delivery with authored geometry and private memory.

| Variant | Cartridge SHA-256 |
| --- | --- |
| legal-front | `dabbf3aef87cba4344ce033e1b556f52eafb4ec1cd2ba405cab7f9b9d1099b94` |
| legal-back | `89261feecda5316d920c9d9c6339f5b32640606c5006303b1b0094be9a360538` |
| four-front | `6ff233183649983d57e6f87a985066bc41dbf921be7f7cf3bc18e87e8a25c04d` |
| four-back | `81c9f23eafe3a5c165beafaf8cadd198e32c94b2a2c1ca2ad5cb1934ccecf488` |

Raw packets and engine identities are archived under the
four-front ROM digest, alongside the historical worker comparison.

## Graphics startup after serial DMEM and IMEM DMA

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 used standalone ROM `c9361abe5c4a0f88ea7c160897a69a1029720a7679f64561a6fd5a608b6883f3`.
Both boots passed all 12 trials for payload, guard, release-phase,
END/CURRENT, terminal cursors and interrupt order. Each release
used the transition to VI_CURRENT 118 with scanout closed.
[Fixture and decoder](rdp.md#graphics-startup-after-serial-dmem-and-imem-dma)

At release, the predecessor START, END and CURRENT were identical
across arms. DPC STATUS was `080` with the prior FullSync already
acknowledged, and `0E8` with the prior draw still running.
Both launch states were present on either side of release.
The active arm's predecessor DP was observed and acknowledged
independently of the new producer's terminal DP.

These signed Count brackets are relative to the SP release store.
A zero-BUSY marker is the RSP's first zero read followed by its
SP signal write. The CPU also retains a separate clear sample
with a terminal cursor if it observes one. All 24 IMEM zero-BUSY
markers and START writes appeared in distinct CPU samples. The
apertures may still touch or overlap.

| IMEM and prior state | DMEM admission | DMEM zero BUSY | IMEM admission | IMEM zero BUSY | START | END +8 | Old raw DP |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| short-drained | +52 to +676 | +388 to +879 | +628 to +1,088 | +854 to +1,497 | +1,292 to +1,878 | +2,019 to +2,505 | unobserved |
| short-active | +250 to +723 | +467 to +940 | +702 to +1,174 | +920 to +1,394 | +1,379 to +1,945 | +1,958 to +2,491 | +3,626 to +4,433 |
| long-drained | +219 to +660 | +408 to +858 | +655 to +1,082 | +1,312 to +1,725 | +1,721 to +2,103 | +2,327 to +2,712 | unobserved |
| long-active | +122 to +720 | +372 to +936 | +603 to +1,171 | +1,155 to +1,783 | +1,539 to +2,059 | +2,227 to +2,704 | +4,205 to +4,839 |

| IMEM and prior state | IMEM admission to zero BUSY | IMEM zero BUSY to START | DMEM / IMEM BUSY observations |
| --- | ---: | ---: | ---: |
| short-drained | -215 to +813 | +8 to +865 | 6/6 · 2/6 |
| short-active | -227 to +669 | +8 to +1,006 | 6/6 · 6/6 |
| long-drained | +243 to +1,056 | +9 to +778 | 6/6 · 6/6 |
| long-active | +8 to +1,144 | -208 to +888 | 4/6 · 6/6 |

Paired START contrasts preserve the full apertures.

| Contrast | START delta | END +8 delta |
| --- | ---: | ---: |
| short-active minus short-drained | -499 to +653 | -492 to +368 |
| long-active minus long-drained | -506 to +338 | -483 to +371 |
| long-drained minus short-drained | -102 to +811 | -123 to +691 |
| long-active minus short-active | -321 to +678 | -227 to +739 |

Selected ares `61d2149d` retained both DMA stages and completed the drained
controls. Its active arms left CURRENT on the old range at the
first +8 offer. When CURRENT advanced, it already showed +48.
Selected Mupen `6a72aebb` returned the DMA zero markers and START together
in its first sample, without an in-flight BUSY sample. Its active
arm had already drained the prior draw at release.

| Engine | 0x800 drained START | 0x0F80 drained START | 0x0F80 active START |
| --- | ---: | ---: | ---: |
| N64 | +1,292 to +1,878 | +1,721 to +2,103 | +1,539 to +2,059 |
| ares | +1,170 to +1,652 | +1,387 to +1,812 | +1,305 to +1,817 |
| Mupen | -53 to +341 | -9 to +183 | -32 to +305 |

The 0x800 arm retains #385's transfer length as a companion.
Its release bracket also includes the serial DMEM prelude and
the fixed producer prologue. The old #385 START bracket and the
live SM64 END timings remain separate observations.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `8cfe9d514ba81b268503990159fa3b94a3f81443e7a8a2a802e7f4ca863d53fe` |
| N64 B | `a9ff7b6c27bce40912e7471d7c8f8e9a7058952ad19f001683a2d4176cceca38` |
| ares | `eab0b4af8f413cb298f3fd06365d61d95125004c1ca15ee6fe7ac6cd42e0019a` |
| Mupen | `39e2366fda24acd2cdfa528f0b45a856101d743e4cec40d384abc797301555b0` |

The validation archive is indexed by the standalone ROM SHA-256.

## Branch demand with matched refresh and VI windows

Two independent cold NTSC N64 EverDrive-64 X7 boots with an Expansion Pak
ran standalone ROM
`f38331a5344e43b105be409c7a4870bbd1dda40d9b0039dee02c6233836be7e6`
with libdragon `e356bf3f56f7`. Both passed all 208 empty-queue and 48
silent-PCM demand checks, including 104 refresh pauses at 2,804–3,222 Count.
Each pause was followed by at least 45 ms with refresh enabled.
[Fixture and decoder](cpu.md#branch-demand-with-matched-refresh-and-vi-windows)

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
[Fixture and decoder](cpu.md#empty-ai-queue-demand-near-a-vi-line-transition)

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
[Fixture and decoder](cpu.md#branch-demand-with-silent-ai-dma)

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

## VI register read timing

Two independent cold NTSC N64 boots used the same standalone ROM
with libdragon `e356bf3f56f7`, the Expansion Pak, and the EverDrive-64
X7 volatile upload. The ROM SHA-256 is `fb8d20f761ba2faa080231d0b275009cdc056c87ee4d213da96073427c84b004`.
All 1,536 arms on each boot passed the geometry, readback, sum,
and device-idle checks. The enabled beam advanced with H_START zero,
and the format-off arm kept scanout disabled.
[Fixture and decoder](cpu.md#vi-register-read-timing)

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

## Instruction-cache demand during scanout

The standalone phase cartridge passed its geometry, beam, device-state
and return-signature controls on two independent NTSC N64 cold boots.
Both used the Expansion Pak, EverDrive-64 X7 and libdragon `e356bf3f56f7`.
The tested ROM SHA-256 is `510511eb7add8f046df3275c8abc8db2228ddb943ef0653857ad12a577678e62`.
The standard Accu64 image matches the earlier #39 qualification's
loadable segments apart from the revision label.
[Fixture and decoder](cpu.md#branch-demand-during-ntsc-scanout)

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
[Fixture and raw records](cpu.md#instruction-cache-demand-fetch)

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

## RSP scalar store aliases

ID 233 produced the same thirteen observations in two independent
cold NTSC N64 boots of the standard cartridge and a separate
focused boot. The standard ROM SHA-256 is
`240f5c032b3eab306a827ffcbd8fe6e6c5a8f1c058eec708641a1992fbdc4fda`.
TAS-Mini used its Expansion Pak, EverDrive-64 X7, four neutral
controllers and libdragon `e356bf3f56f7`.
[Fixture](rsp.md#scalar-store-opcode-aliases)

The source word was `A1B2C3D4`. The aligned target started at
`20468ACE` with next word `EFCDAB89`. Every arm preserved
both outside guard words. The valid NOP, SB, SH, and SW
controls produced the expected distinct byte footprints.

| Candidate major | Effective DMEM address | Target word | Next word | Matched control |
| --- | ---: | ---: | ---: | --- |
| `2A` | `250` | `A1B2C3D4` | `EFCDAB89` | SW |
| `2C` | `250` | `D4468ACE` | `EFCDAB89` | SB |
| `2D` | `250` | `C3D48ACE` | `EFCDAB89` | SH |
| `2E` | `250` | `A1B2C3D4` | `EFCDAB89` | SW |
| `2F` | `250` | `A1B2C3D4` | `EFCDAB89` | SW |
| `2F` | `253` | `20468AA1` | `B2C3D489` | SW |
| `2F` | `FFF` | `20468AA1` | `B2C3D489` | SW |

The final pair spans DMEM words at `FFC` and `000`. In all 39
arms the RSP wrote tag `00005C39`, halted with BROKE at PC
`53C`, and asserted raw MI.SP. The CPU ACK cleared MI.SP.
The guest reported `OBSERVED 00001FFF` on each targeted run.

The second full boot reproduced all 820 prior row outcomes.
The first differed only at #1137. One sample read CURRENT
and STATUS `270060/1E8` in the +8 to +50 Count aperture. The
same transient was recorded in the earlier #1153 qualification.
#1140 passed on both boots. The host suite ran 75 tests with
three skips and no failures. All eight existing build
configurations compiled. The standard build and builds with
up to two optional diagnostic groups include #233.

| Evidence | SHA-256 |
| --- | --- |
| First full raw USB | `a0c4bac6e5780e5e81a469577a70bf0bd2c8ccfd3bbd520b5b3d401a9a85234e` |
| Second full raw USB | `e77ba957413621d823b31d58fe2ba037eaeb70d69fc95462669dd4bd353dead3` |
| Focused ROM | `eedc295899f431f270672e060394c993061f88e9f12660359da1545050cb0999` |
| Focused raw USB | `dd15790a5de029280893f80463db4423fa9f553d667a55710b8d50f97857a820` |

The exact ROMs, captures and per-arm verification are archived by
standard ROM SHA-256 under `Accu64Validation/runs`.

### Earlier scalar memory characterization

The SM64 research fixture `rsp-scalar-memory-alias-n64-01`
recorded 85 rows and paired matching USB reads. Its standalone
ROM SHA-256 is
`f774df5919705aed7e8982d25efabc0500feff64593e25e0b4df92cd33ad0a9d`.
The raw packet SHA-256 is
`650a52271089484a7eff7bf9116aa4d0c1f1c37ff6e0db52f8d31d627473b059`.

Accu64 retains the 40 synthetic store rows from that packet.
Each major from `28` through `2F` was tested at all four
byte alignments and at the `FFF` wrap with displacement `−0x73`.
All five `2F` rows match SW. The earlier fixture records the
same store widths for `2A`, `2C`, `2D` and `2E` shown above.
[Archived hardware rows](../tests/fixtures/rsp-scalar-store-n64.txt)

The host checker uses the archived matrix to verify all 39
previously recorded #233 arms, with a separate check for the
tagged BREAK and ACK. The extra alignment coverage belongs to
the archived hardware fixture. The comparison runs offline.
[Host checker](../tools/check_rsp_store_alias.py)

## EEPROM reply gap and packet shape

The updated #585 passed two independent full cold NTSC N64 boots
using an Expansion Pak, four neutral controllers, EverDrive-64 X7
and libdragon `e356bf3f56f7`. The exact EEPROM-enabled ROM SHA-256
is `a7dc3dae54d3b6cf1dc7f8dd12b96f857df59849d19d32866e222fc2a5b40485`.
[Fixture](si.md#cartridge-eeprom-write-timing)

Each cold boot ran twelve single writes and the eight paced writes
after explicit `RUN 585` selection. The forward and reverse matrix
crosses three RD64B issue gaps with the original FE-trailer and
zero-padded reply-slot FE packets. The same scratch block and
replacement word were used throughout and the original word was
restored between visits. All 40 timed writes returned raw `00`.

| Requested gap, Count | Measured WR IRQ to RD issue | WR IRQ to RD IRQ | RD issue to RD IRQ | Padded minus trailer, RD issue to IRQ |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 59 to 85 | 40,800 to 40,854 | 40,736 to 40,774 | −38 to +26 |
| 8,192 | 8,221 to 8,247 | 40,802 to 40,855 | 32,576 to 32,613 | −37 to +26 |
| 49,152 | 49,180 to 49,209 | 77,475 to 77,525 | 28,287 to 28,325 | −30 to +33 |

The +8,192 Count delay changed the subsequent RD64B interval by
−8,198 to −8,123 Count. The paired WR IRQ to RD IRQ change was
−52 to +55 Count. The long wait still left about 28,300 Count between
RD64B issue and raw MI.SI. All three packet-shape contrasts overlap
zero at the sampling resolution. The measurements bracket the X7
transaction without identifying a programming-completion edge.

All 24 single writes received ready status on their first status
probe. The observed first-ready upper bounds were
33,856 to 33,906 Count from the write RD64B IRQ. The unpadded
status RD64B bracket was 29,804 to 29,962 Count. The paced
series from the first WR64B issue through the final guest delay
took 4,851,730 to 4,851,784 Count. Retail EEPROM remains
unmeasured.

The full 512 bytes of the dedicated save matched after reboot in both
full runs and in the focused run. The mismatched-marker run skipped
#585 and retained the full save. Every check used the appropriate
named save and verified whole-image restoration without repair.
Both full boots reproduced all 819 other results. All eight
diagnostic configurations compiled. The host suite ran 75 tests
with three skips and no failures.

| Evidence | SHA-256 |
| --- | --- |
| First full raw USB | `e745d8835948e890198584d67878021dcb0f913266843974c6f98fd694a13040` |
| Second full raw USB | `697fcedecae86f7bf021b174ac7f6f56643e3d659c06af39f7729922378dc0e5` |
| Focused ROM | `305c9a29851e36bc1a44daf26d15605130334b3789bf4d542aba08b268db313f` |
| Focused raw USB | `435c58ed399545fcede7c34e1bc7257c6ef57906b0face3eae2a74799cdf0793` |
| Mismatched-marker raw USB | `bef4c8714b7d3d1dc2aefcf758fe25b7dee2c2adf8de32b25d806c46c4aec4ba` |

The full and focused ROMs, raw brackets, signed contrasts and save
verification are archived by full ROM SHA-256 under
`Accu64Validation/runs`.

### Direct SummerCart64 4K EEPROM control

Two direct SummerCart64 cold boots of the exact X7-focused #585 ROM
`305c9a29851e36bc1a44daf26d15605130334b3789bf4d542aba08b268db313f`
passed the twelve single writes and the eight-write series. The
NTSC N64 used an Expansion Pak and four neutral controller ports.
The measured relay-off intervals were 5.030 and 5.025 s. Each run
uploaded the dedicated 4K test seed by USB and independently read
back all 512 bytes before boot and after the test. Both copies
matched without repair.

| Requested gap, Count | SC64 WR IRQ → RD issue | SC64 WR IRQ → RD IRQ | SC64 RD issue → IRQ | Same-ROM X7 RD issue → IRQ |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 59…85 | 41,040…41,094 | 40,976…41,014 | 40,736…40,774 |
| 8,192 | 8,221…8,247 | 41,042…41,131 | 32,816…32,889 | 32,568…32,614 |
| 49,152 | 49,180…49,209 | 77,715…77,806 | 28,527…28,606 | 28,292…28,317 |

The +8,192 gap shortened the SC64 RD interval by 8,099–8,197
Count across both shapes. The paired WR IRQ to RD IRQ change
spanned −51…+79 Count. Padded-minus-trailer differences included
zero at all three gaps. All writes returned `00`, and all first
status replies were ready `00 80 00` with no busy sample. The
ready upper bounds were +34,091…+34,150 Count from raw write RD
IRQ, compared with +33,856…+33,906 on the same-ROM X7 control.
The eight-write SC64 series ran +4,291,337…+4,291,420 Count
from first WR issue to last raw write IRQ, compared with
+4,289,217…+4,289,243 on X7. Through the final status IRQ it
took +4,887,160…+4,887,338 versus +4,884,800…+4,884,825.

A separate two-boot SC64 control used ROM
`4f896e196e0b225386e33447f27ea2a669fccafbf970d5a2a6ad164f025eb661`.
It sends the libultra-style `00000000ff010300fffffffffe` status prefix
and reply-slot FE on the paced writes. Single-write gaps still cross
both packet shapes. All writes and whole-save restoration passed.
The status WR IRQ→RD issue bracket was 59…171 Count and WR
IRQ→RD IRQ was 30,720…30,810. The RD issue→IRQ bracket was
30,572…30,730 versus 30,044…30,261 on the unpadded SC64 control.
The upper readiness bounds were +34,618…+34,680 Count. The paced
series took +4,291,323…+4,291,360 through the final write IRQ and
+4,888,155…+4,888,240 through the final status IRQ.

These flashcart observations bracket SI service and the latest
observed ready reply. The EEPROM programming-completion edge and
retail EEPROM timing remain open. Both ROMs, the four SC64 wire
captures, the same-ROM X7 evidence, and signed comparisons are
archived under the focused ROM SHA-256 in `Accu64Validation/runs`.

## Wrapping IMEM DMA at paired refresh phases

ID 1045 passed sixteen trials in two independent cold NTSC N64
boots with an Expansion Pak, EverDrive-64 X7, four neutral
controllers and libdragon `e356bf3f56f7`. The exact ROM SHA-256 is
`7d242035603dcf405be7fc433b5e5c3ab6dad078d9b7f28895f32871bf6bb2be`.
[Fixture](rsp.md#wrapping-imem-dma-at-paired-refresh-phases)

Both phase arms preserved the original #1044 primary source
`3BBFA0`, source span end `5BA7A8`, local address `13F0`
and eight-byte successor at `3BD120`. The RSP binary matches
the original cartridge byte-for-byte. Both arms use the same
compiled CPU polling loop, including uncached reads of both
destination words. The VI CONTROL, H_TOTAL, LEAP, H_START and
V_START snapshots were stable across the phase visits.

Release followed the observed RI BANK edge by
262 to 325 Count in the early arm and
1,542 to 1,584 in the late arm. Both BANK
polarities were sampled in both visit orders. RI was read before
release with the same settling wait in both arms. Native refresh
remained enabled throughout.

| CPU witness | Early | Late | Paired late minus early |
| --- | −--: | −--: | −--: |
| Row 4 sample, Count from release | 2,557 to 2,823 | 2,594 to 2,750 | −229 to +193 |
| Row 128 sample, Count from release | 70,785 to 71,208 | 70,914 to 71,119 | −294 to +333 |
| Row 250 sample, Count from release | 136,633 to 136,945 | 136,668 to 136,885 | −277 to +202 |
| Row 4 to 128, bytes per Count | 7.401 to 7.460 | 7.409 to 7.459 | −0.051 to +0.058 |
| Row 128 to 250, bytes per Count | 7.559 to 7.621 | 7.567 to 7.620 | −0.053 to +0.060 |
| First outgoing word, Count from release | 139,567 to 140,069 | 139,616 to 139,892 | −397 to +323 |
| Terminal DMA drain, Count from release | 139,635 to 140,166 | 139,672 to 139,972 | −494 to +257 |

The comparison uses the raw cursor and Count brackets inside each
row. Both phase-arm estimates retain the slower early segment,
and the paired bounds for the two launch offsets overlap zero.
These offsets sample launch phase at the native refresh interval.
A change in refresh rate or an exact outgoing-write service time
remains unmeasured.

The incoming and outgoing payloads, guards, BUSY/FULL, terminal
cursors and independent BREAK/ACK matched. #1044 and the separate
#393 queued 2 KiB write matched on both cold batches. The second
boot reproduced all 819 previous outcomes. The first differed
only at #548, which flagged the reply and data guard on its
first port-2 read (`0x00010022`). All eight build configurations
compiled. The host suite ran 75 tests with three skips and no
failures.

| Evidence | SHA-256 |
| --- | −-- |
| First cold raw USB | `eebd63e5b7552ce8749d75c5ec14a5897299968364c10c70a9a1445556fb5cb6` |
| Second cold raw USB | `28bd6adaea0a2ff1168e8dd22976af0ad0d8bf53490444a4303ba0fa8379995b` |
| Sealed ares v20 on original #1044 | `8652b33880ffa11dbd7e52f46798abb17b1e037e15132485ce4e7a14b5390d47` |
| Progressive Mupen worker on original #1044 | `d3b34e4e08f0e2675752ec2be1bedc573ddd724c672bdd3d84678b1fff994e9c` |

The exact ROM and full Count/cursor records are archived by ROM
SHA-256 under `Accu64Validation/runs`.

## Cartridge EEPROM write timing

ID 585 passed on three independent cold NTSC N64 boots with an
Expansion Pak, EverDrive-64 X7, four neutral controllers and libdragon
`e356bf3f56f7`. The exact EEPROM-enabled ROM SHA-256 is
`a16b67af95a1a84e89e3d99641e6d2bfee5cdbd92913cf68f2eb40c00090ffcb`.
[Fixture](si.md#cartridge-eeprom-write-timing)

Each boot accepted three single 8-byte writes and an eight-block series.
All 33 timed writes returned raw `00`. The first status reply after
all nine single writes was `00 80 00` (4K, ready). The guest issued
that status command +757 to +808 Count after the raw write
RD64B IRQ. The first ready reply supplies upper bounds of
+33,854 to +33,904 Count from that IRQ. No reply showed busy.
The probe leaves readiness before the first sample unresolved.

| Interval | Physical bracket, CP0 Count |
| --- | ---: |
| Write WR64B issue to raw MI.SI | +2,300 to +2,938 |
| Write RD64B issue to raw MI.SI | +40,716 to +40,821 |
| Status WR64B issue to raw MI.SI | +2,317 to +3,129 |
| Status RD64B issue to raw MI.SI | +29,852 to +29,938 |
| Paced series first WR64B to last raw write IRQ | +4,289,197 to +4,289,234 |
| Paced series through final 12 ms delay | +4,851,864 to +4,851,878 |
| Paced series through final status IRQ | +4,884,882 to +4,884,931 |

All eight scratch blocks and both guards matched after restoration.
The host independently verified all 512 bytes of the named X7 save
before and after each cold boot, with no repair. A separate cold
control with a mismatched trailing marker skipped the write and kept
the full save unchanged. The regular batch skipped #585 and each
explicit `RUN 585` returned MATCH. Boots one and three preserved
all 818 prior outcomes. The second
cold batch also recorded a #1147 force-only color discrepancy
before any EEPROM writes. The returned word was `03810381`. The
qualified word is `0B830381`. That visit passed the RDP timing,
depth and guard checks. #1147 matched on a cold comparison boot
of the prior ROM and on its targeted rerun. All eight build
configurations compiled. The host suite ran 75 tests with three
skips and no failures.

These results characterize the X7 EEPROM backend. A retail EEPROM
cartridge was unavailable for qualification. The one-field SM64
save-path difference remains separate from these device measurements.

| Evidence | SHA-256 |
| --- | --- |
| First cold raw USB | `25b7a012346e3459d4ede6fed029e2416fc7f9ccfdfb68b67df58de766abb15c` |
| Second cold raw USB | `5f62dfd3a0efabb21828004a6bab1dc10beff6f4e7021b565086c4b9550c8200` |
| Third cold raw USB | `848d64536179bb5e7bc20b02bd2099b5db2cf0134ec55122153a00eea3ffb502` |
| Prior ROM #1147 cold comparison and rerun | `aab6c115c32c32ad1b063f5fde761c283bf5a7a4b3bf44461de258d5303857d5` |
| Mismatched-marker raw USB | `3704c9f349476bc68958cd26e1718274f7fbd1fbca111a30c29c33cc50c64464` |
| 512-byte seed and restored save | `7ab9236af4a722898e5c23fee7acc9069681d0c138798a54fafc15a2295c7b8c` |

The exact ROM, raw captures and verification scripts are archived
by ROM SHA-256 under `Accu64Validation/runs`.

## Eight-byte DMEM write behind a maximal IMEM read

ID 1044 passed all 12 trials in two independent cold NTSC N64
boots of the scored cartridge. The console used an Expansion Pak,
EverDrive-64 X7 volatile USB upload, four neutral controllers and
libdragon `e356bf3f56f7`. The exact ROM SHA-256 is
`6a2a630ebff7f8ad5772ec44ef1270a0850a730c7f8f9e5397a35f5933bef675`.
[Fixture](rsp.md#eight-byte-dmem-write-behind-a-maximal-imem-read)

The RSP's STATUS before WR_LEN showed BUSY with FULL clear. The
post-store STATUS showed BUSY/FULL after the RSP wrote both DMEM
words. In the mutation arm, the outgoing write returned `64A91F30`
and `B5D2E077`. The unchanged-pattern arm returned `EA4B1D28`
and `59398C00`. The CPU retained both RDRAM sentinels and observed
matching primary IMEM/source cursors at rows 4, 128 and 250 while
the successor waited. Terminal IMEM, destination guards, DMA
addresses and LEN aliases matched.

| Arm | First change after release, Count | BUSY clear after release, Count | First change minus BUSY clear, Count | Raw MI.SP minus BUSY clear, Count | Active short BUSY observed |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original words | +139,122 to +139,526 | +139,122 to +139,526 | −212 to +212 | +901 to +2,401 | 0/6 |
| Post-offer replacement | +139,036 to +139,462 | +139,036 to +139,462 | −238 to +238 | +902 to +1,230 | 0/6 |

The CPU saw active successor BUSY in 0 trials. It saw
both words changed in the first publication sample in 12 trials.
The two sequential reads share one bracket, so a mixed sample
bounds publication within that aperture. The CPU also sampled
raw MI.SP clear at drain and before requesting the later BREAK.
The requested BREAK set raw MI.SP and ACK cleared it.

The focused calibration included a cold boot and a targeted rerun.
Its 12 trials also preserved the original and replacement outcomes.
The focused observer caught active successor BUSY in three trials
and one changed word in the first publication sample in two trials.
The scored cartridge runs #1044 with the maximal-DMA family to
acquire the same contiguous arena. The late full-batch pilot
reached the memory guard in both #1044 and the subsequent #393
selection. Both final cold batches reproduced all 817 prior
outcomes, including #393. All eight build configurations compiled.
The host suite ran 75 tests with three skips and no failures.

| Evidence | SHA-256 |
| --- | --- |
| First cold raw USB | `a23f078825077fee4b0028a38bc77c35c90895a289ca023fdef67d01f43f8c66` |
| Second cold raw USB | `78c60de80cc3b5c679bb09f6bd71673449d759d47aa36a3a4e1e8d84a515d085` |
| Supplied progressive emulator receipt | `7c612847e862cc6a99950767d8f4a131677aa4de6528fa74cd7623fc53f3b2ef` |

The ROM, raw captures and exact signed ranges are archived by ROM
SHA-256 under `Accu64Validation/runs`.

## CPU DMEM read at DMA ownership rollover

ID 1043 passed 336 load and no-load trials, plus eight promotion
references, on two independently cold NTSC N64 boots and their
targeted USB reruns. The console used an Expansion Pak, EverDrive-64
X7, four neutral controllers, and libdragon `e356bf3f56f7`. The exact
ROM SHA-256 is
`2c39287ccbf6ec2656c9706c9d8fc4fbe1f85fce7204bc1e32236de40f94b57c`.
[Fixture](rsp.md#cpu-dmem-read-at-dma-ownership-rollover)

The primary and successor sources begin at `279000` and `27A000`.
Both start writing at DMEM `400`. The initial, primary and
successor words are `67A92C51`, `18DB6E43` and `936CD280`.
The 2 KiB terminal check and outside guards passed in every arm.
The independent promotion apertures span +195 to +378 Count
relative to HALT release across the cold and targeted launches.

| CPU load | Early aperture, Count | Settled aperture, Count |
| --- | ---: | ---: |
| Idle | 16 to 19 | 16 to 16 |
| Single owner | 123 to 224 | 15 to 16 |
| Queued | 138 to 263 | 15 to 16 |

The paired early queued-minus-idle difference was
+122 to +244 Count. The queued sweep observed
the primary pattern with BUSY/FULL before the load and BUSY
after it. On one launch the load bracket was 246 to 286
Count and returned the primary word with SP_STATUS
`04C` then `044`. Its separate no-load visit anchor
bracketed promotion at 280 to 378 Count using the same
launch-relative Count convention. The returned-word comparison and
the independent promotion aperture leave the exact order of a
CPU port grant and successor promotion unresolved in those overlaps.

The sweep returned both words across repeats at phase offsets
−72, −54, −36, −18, +0 Count from the no-load promotion midpoint. The exact
returned word, phase, signed interval and matched cursor are kept
in the raw records.

Test #1040 matched in both cold and targeted runs with its source
and thresholds intact. The same 816 prior outcomes were reproduced
in both cold batches. All eight diagnostic build combinations
compiled. The host suite ran 75 tests with three skips and no
failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| First cold boot and USB selections | `b3d9f978018ea88b29c85f6b42d724cb3928b80eecead85d6c3c74214593f12d` |
| Second cold boot and USB selections | `bb13ae7287978f71117645d4db147865775211b6fea28dce415fb7e0ff8cd1bd` |
| Supplied ares #1040 owner-boundary receipt | `4fb11d928170af692139f79f7b423320bb1450f59fd9701367e8a81172a8faeb` |

The exact ROM, captures and signed intervals are archived by ROM
SHA-256 under `Accu64Validation/runs`.

## SI publication after RSP BREAK

ID 1042 matched all 48 trials on two independent cold NTSC N64
boots and their targeted USB reruns. The console used an
Expansion Pak, an EverDrive-64 X7 and libdragon `e356bf3f56f7`.
One boot detected four neutral controllers and the other detected
none. The exact ROM SHA-256 is
`d0d63d73ee463837e4abcbcc03e18d990f1ee5c4696703ea360dff9fe60dc944`.
[Fixture](si.md#si-publication-after-rsp-break)

The halted arm asserted raw MI.SP with HALT, BROKE and DMA_BUSY set.
Early SI publication and raw MI.SI then occurred while those three
SP status bits were still set. Both modes copied the exact new
packet, including marker `34026282` and P1 word `00000000` for
four neutral controllers or `FFFFFFFF` for the no-wire packet.
Late SI publication updated backing RAM after DMA drain. Both
modes retained marker `34023141` and P1 sentinel `6C334812` in
IMEM. The disjoint control retained the old packet in both places.
Final IMEM, SI guards, terminal PC and raw interrupt ACK matched.

The signed intervals include the CPU observation aperture. The
fixture samples SP_STATUS during the transfer and reads IMEM and
SP_PC after drain.

| Controllers | RSP | SI schedule | DMA drain minus raw MI.SP, Count | New backing word minus DMA drain, Count |
| --- | --- | --- | ---: | ---: |
| Four | Running | early | −144 to +144 | −35,060 to −34,721 |
| Four | Running | after-drain | −155 to +155 | +87,319 to +87,710 |
| Four | Halted | early | +69,972 to +70,282 | −35,791 to −35,398 |
| Four | Halted | after-drain | +68,545 to +68,850 | +87,325 to +87,707 |
| None | Running | early | −145 to +145 | −34,165 to −33,654 |
| None | Running | after-drain | −143 to +143 | +38,546 to +38,891 |
| None | Halted | early | +70,134 to +70,430 | −34,631 to −34,253 |
| None | Halted | after-drain | +68,535 to +68,881 | +38,549 to +38,891 |

The cold and targeted batches retained #1041 and the prior
815 test outcomes for the corresponding controller profiles.
The calibration build placed #1042's trace allocation before the
fixed RDRAM reservation for #1036. The final build allocates the
trace after those reservations. An intermediate cold boot exposed
a #394 initial FULL reading that the confirming SP_STATUS read did
not reproduce. The observer now continues until both reads agree.
A #1137 later retry sampled CURRENT `270118` and STATUS `170`.
Its retry check admits the observed TMEM_BUSY bit and preserves the
exact fast-pair check. Both earlier rows matched on the final ROM.

All eight diagnostic build combinations compiled. The host suite
ran 75 tests with three skips and no failures. Qualification used
raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Four-controller raw USB | `ef0901eccc36221aeff127a643ad7747d7db9c4f0928c554d1d637c1516cc4e7` |
| No-controller raw USB | `de1a9923f76ba0947ace98439ea6d2595cbf2e8fd86f37da0f62a463a29ff4cc` |
| Offline progressive Mupen game receipt | `f89f9c6fcfbaf600661cd6a531bb3d8ebb3c40148f2a7909fcf8361b6238978c` |

The exact ROM, captures and all signed intervals are archived by ROM
SHA-256 under `Accu64Validation/runs`.

## SI publication at a later SP source row

ID 1041 matched all 48 trials on two independent cold
NTSC N64 boots and their targeted USB reruns. One boot
detected four neutral controllers. The other detected
none and issued real SI writes and reads with a no-wire
PIF packet. The exact ROM SHA-256 is
`efb0469de3c3846c97d5a9950252fe0f9912a9e9f3c7112bb1c2017c18a3dc8a`.
The console used libdragon `e356bf3f56f7`, Expansion Pak
and EverDrive-64 X7. The independent #388 control also
matched in all cold and targeted runs. An intermediate
cartridge captured 72 more passing #1041 trials on three
cold boots and their reruns. Its loadable segments differ
only in the revision label and one #1155 scoring immediate.
The table combines all these passing #1041 trials.
[Fixture](si.md#si-publication-at-a-later-sp-source-row)

The guest schedules fresh WR64B upload and RD64B read
as one transaction. An intermediate no-controller build
staged WR64B before the intended late schedule. The new
backing word appeared 4,012–7,051 Count before the intended
crossing despite a later RD64B. The final guest records
the fresh upload and both completion observations.

The selected 64-byte packet occupies row 64 of an authored
120-row wrapping read. The CPU separately brackets the
first new marker in backing RAM, raw MI.SI and the SP
cursor moving past the marker parcel. All three SP samples
show DMA busy and matching source/local progress. The
signed intervals include the CPU observation apertures.

| Controllers | Bank | SI schedule | New word minus crossing, Count | Raw MI.SI minus crossing, Count | SP row at publication |
| --- | --- | --- | ---: | ---: | ---: |
| Four | DMEM | disjoint | −27,908 to −27,101 | −27,772 to −26,875 | 14 |
| Four | DMEM | early | −18,610 to −17,826 | −18,475 to −17,614 | 31 |
| Four | DMEM | late | +14,617 to +15,294 | +14,735 to +15,525 | 91 |
| Four | IMEM | disjoint | −27,938 to −27,084 | −27,810 to −26,882 | 14 |
| Four | IMEM | early | −18,474 to −17,592 | −18,345 to −17,362 | 31 |
| Four | IMEM | late | +12,385 to +15,357 | +12,576 to +15,558 | 85 to 91 |
| None | DMEM | disjoint | −27,924 to −27,078 | −27,794 to −26,823 | 13 to 14 |
| None | DMEM | early | −18,487 to −17,726 | −18,357 to −17,516 | 31 |
| None | DMEM | late | +15,269 to +15,988 | +15,396 to +16,192 | 92 |
| None | IMEM | disjoint | −27,798 to −27,043 | −27,669 to −26,840 | 14 |
| None | IMEM | early | −18,397 to −17,709 | −18,270 to −17,512 | 31 |
| None | IMEM | late | +13,424 to +16,182 | +13,609 to +16,372 | 87 to 93 |

The DMEM resident word was `34021947`. The early DMEM
runs read the published marker `34026282` and the exact P1 word
from that packet. P1 returned `00000000` with four neutral
controllers and `FFFFFFFF` in the no-wire packet. Late
and disjoint arms read `34023141` and the original sentinel
`6C334812`. On the instruction path the same resident,
new and old instructions yielded `1947`, `6282` and `3141`
when executed. The terminal-bank checks account for the
DMEM witness stores. Banks, cursors, packet guards and
acknowledgements all passed.

The initial calibration read the row marker close to
the cursor crossing. It could still observe the preceding
row. The scored fixture samples after another 1,024 bytes
of cursor advance and brackets the read or call before the
corresponding slot in the next row. Timing uses the authored
transfer and measured SI schedule. The separate Mupen v27
game receipt motivates the two orders.

On the intermediate ROM, #1155 observed two otherwise
valid successor raw-DP brackets at +169 to +196 and
+162 to +207 Count. The final ROM admits +88 to +224
Count. #1155 matched in both cold batches and the
dedicated no-controller rerun. The four-controller third
USB selection timed out during transcript export. The
#1041 and #388 selections had already completed.

The four-controller batch reproduced all prior outcomes. The
no-controller batch used the established absent-port timing ranges
and skips, with the known X7 #139 difference in both.
All eight diagnostic build combinations compiled.
The host suite ran 75 tests with three skips and no
failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Four-controller boot A and USB selections | `50ffff8afb0b0ee69f749239d23f2df5d5f6f3407afbe5196bf912a76cd2cea9` |
| No-controller boot and USB selections | `14386cfee18dc5e92a9987dc2ef33737110c1d474765d173ec3d9e8fb585275a` |
| Prior-equivalent four-controller boot A | `f29de4898ee919f88a5132eb402c4060c0ea65c84fa7ee4e66f3fe580dd07f79` |
| Prior-equivalent four-controller boot B | `13ba5831974720f16ccdbf3af9d706bd7ea8be7f027314aa99df01509f6f3305` |
| Prior-equivalent no-controller boot | `44fb459fc9400cbfba7c7360987792fe8780db20a07053b7af251e96e5b0ffeb` |
| Initial calibration, including preceding-row captures | `d5a25e716290c48e624ed7269a512406fcb638eeefdf0af3a7a5cdff71f54ffa` |
| No-controller staged-upload calibration | `d595cbb95ba1721baee26214b8b4f1f63db7ce502863f7ee8173db635b22a292` |
| Exact offline Mupen game receipt | `e162f0748a30004676e27f279650d070c3c6d5bdbcd15cc9c3bf498d68ecb105` |

The exact ROM, raw captures and verified signed brackets
are archived by ROM SHA-256 under `Accu64Validation/runs`.

## CPU DMEM read during queued RSP DMA

ID 1040 passed all 96 trials on two cold NTSC N64 boots
and their dedicated USB reruns. The ROM SHA-256 is
`6a5346a7a68f7b803633f6bbc19690fe3082197eacf3be16c473adca30d48501`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Test #1038
also matched in the cold and targeted batches.
[Fixture](rsp.md#cpu-dmem-read-during-queued-rsp-dma)

The Count aperture contains one uncached CPU DMEM load
and one dependent integer instruction. STATUS samples
precede and follow that bracket. The two status digits
below are DMA_BUSY and DMA_FULL. The remaining word counts
successors still to be offered by the RSP.

| Checkpoint target | Arm | Load aperture, Count | BUSY/FULL before and after | Remaining offers |
| --- | --- | ---: | --- | ---: |
| +128 | No DMA | 15 to 16 | `00` → `00` | 0 |
| +128 | Single | 132 to 133 | `10` → `00` | 0 |
| +128 | Queued chain | 132 to 133 | `11` → `11` | 255 |
| +2,048 | No DMA | 15 to 16 | `00` → `00` | 0 |
| +2,048 | Single | 15 to 16 | `00` → `00` | 0 |
| +2,048 | Queued chain | 41 to 82 | `11` → `11` | 223 |

At the later checkpoint the chained load extends the
no-DMA aperture by +25 to +67 Count and
the single-transfer aperture by +25 to +67 Count.
The later chained bracket spans +2,070 to +2,152 Count
from the guest's launch origin. BREAK follows that read by
+19,080 to +19,132 Count.
At the early checkpoint the signed chain-minus-single
aperture was −1 to +1 Count.

The score allows 8–32 Count when DMA is idle, 64–256 for
the early active reads and 24–160 for the later chain.
The single early probe witnesses BUSY before the load
and clear afterward. The queued arm requires BUSY on
both sides and FULL on at least one side. It returns
before BREAK with successor offers still remaining.
The payload, guards, terminal cursors and both LEN
aliases passed, and the guest observed and acknowledged
raw MI.SP in every arm.

The prior opt-in Mupen v27 `#1038` comparison uses ROM
`4B99E856…` and brackets the load together with follow-up
register reads. Eight of its twelve active trials reached
the end of the entire DMA loop before the checkpoint
closed at +152,098 to +159,777 Count. The owner-wait trial
closed all active checkpoints at +2,109 to +2,149 Count.
The new #1040 results use an independent authored fixture.

The earlier calibration builds exposed one #1156 nominal
END write at +170 and +171 Count in the visible 176-byte
write arm. Their idle replays followed the measured active
offer by +5 and +4 Count. #1156 allows up to +256 Count
against the nominal active schedule and keeps the 48-Count
matched replay budget. Both cold batches and dedicated
#1156 selections matched with this allowance.

Both 814-row cold batches and their USB selections
reproduced all prior outcomes, including the known X7
#139 difference.
All eight diagnostic build combinations compiled.
The host suite ran 75 tests with three skips and no
failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `39f358b86435a49a659275144b5fc0903236a85c8211a641af44c70134c0f2c1` |
| Cold boot B and USB selections | `4d7000ee543df99649c41ab795326e7435905474ec6e91aeb839cb6cd5916851` |
| Calibration boot and USB selections | `8be2f7fa7af38c8deb6e699e021543d8c2df59d48d34516ed1130e275c6dfde5` |
| #1156 nominal-jitter calibration | `daab8bf5dbee3ee148233efa76df5ad148b2f3b5f2990bf8bbd3192e233301c9` |
| Offline #1038 serial service comparison | `69078607afff439ce5e178df1becde6c0f3eaad937d239aacf2031fef026cfbe` |
| Offline #1038 owner-wait comparison | `f7ec297ce8d47ffbda2549189b6c3db36b1fb2ea1551011a3f31a8c7b4f828f3` |

The exact ROM, signed results and raw captures are
archived by ROM SHA-256 under `Accu64Validation/runs`.

## Short single-row SP DMA at matched END deadlines

ID 1156 matched all 64 active/idle pairs on two independent
cold NTSC N64 boots and their dedicated USB selections.
The ROM SHA-256 is
`9f714b322307220664f7edf04b369359a4fedc71174d803006efdef4d801805a`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The existing
#1154 control matched in the cold and targeted batches.
[Fixture](rdp.md#short-single-row-sp-dma-at-matched-end-deadlines)

Every launch was at VI half-line 192 with AI idle. Blank
and visible used the same RGBA16 mode and origin with
H_START either zero or `006C02EC`. The idle END writes
began 4 to 6
Count after the paired active pre-write samples. At least
455 SP rows remained immediately after DP ACK in every active
arm. Each direction passed its payload, guard, final cursor,
LEN and raw SP/ACK checks. Every draw reproduced the full
color/depth hashes `438D4965/16F0EEC5` and both surface guards.

Cursor differences are taken immediately after the last
END write. Timing differences are active minus idle-SP
and use each run's last END bracket as its clock origin.
Rows count completed descriptors by the final offer.

| DMA | VI | Final cursor, bytes | Terminal CURRENT, Count | First raw MI.DP, Count | Completed rows |
| --- | --- | ---: | ---: | ---: | ---: |
| 320-byte read | blank | −1,704 | +146,269 to +148,228 | +156,162 to +158,257 | 1,015 to 1,019 |
| 320-byte read | visible | −1,464 | +226,995 to +232,435 | +241,448 to +247,713 | 902 to 906 |
| 320-byte seam read | blank | −1,704 | +165,152 to +166,278 | +176,124 to +177,384 | 954 to 961 |
| 320-byte seam read | visible | −1,864 to −1,624 | +245,055 to +248,160 | +260,587 to +264,189 | 847 to 854 |
| 176-byte write | blank | −1,464 | +119,921 to +121,239 | +127,548 to +128,822 | 1,638 to 1,642 |
| 176-byte write | visible | −1,464 | +188,785 to +191,630 | +201,031 to +203,909 | 1,470 to 1,482 |
| 8-byte write | blank | −560 | +34,860 to +35,526 | +37,161 to +37,742 | 2,982 to 3,011 |
| 8-byte write | visible | −800 to −560 | +48,525 to +49,863 | +51,653 to +52,991 | 2,598 to 2,622 |

The extra raw DP delay with scanout enabled, after
subtracting the corresponding blank active/idle contrast,
was +83,914 to +89,521 Count for the in-page read,
+83,203 to +88,065 for the seam read, +72,568 to +75,536
for the 176-byte write and +14,194 to +15,345 for the
8-byte write. The signed reports retain the independently
bracketed terminal CURRENT, raw DP and their tail.

The fixture scores final post-write CURRENT within a
480-byte allowance of the calibrated signed difference.
It scores terminal CURRENT and raw DP against their own
rounded centers with 10% allowance for this geometry.
The earlier #1154 and q1701 emulator receipts motivate the
short descriptors. They use separate cartridges and workloads.

Both 813-row cold batches and their USB selections reproduced
every prior outcome, including the known X7 #139 difference.
All eight diagnostic build combinations compiled within the
4 MiB budget. The host suite ran 75 tests with three skips
and no failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `70c8b7ff9b6895e7c8f01be79ba41342dfafa9ca47298cbf090ee0f3148ae7ed` |
| Cold boot B and USB selections | `268fdbd1f66342c8ca03059a97c98bffcfb7a8d1d78c840fae6a0d1436577a1d` |
| Calibration boot and USB selections | `9c120fc91510a4fe8ff084675fc1bfb45825b0e9c8041b48306f56c9d36caf1b` |
| q1701 ares SP descriptor census | `89bf0214e04d275821299e714bde3d6a8f7ab5c424374d9e2db0e1d60b4b1cda` |
| #1154 ares composition comparison | `ba4ac69176dfc20cc7c28f68febd311a1044c27a95dbb0dc235acdd841ecd851` |

The exact ROM, verified brackets and raw captures are
archived by ROM SHA-256 under `Accu64Validation/runs`.

## RSP-side 512-byte DMA visibility

ID 1039 matched across 200 trials on two independent NTSC N64 cold
boots and their USB reruns. The exact ROM SHA-256 is
`9451553d9c6d5357b2144ce72153de5950cdef2ad89eef7425e090f72a71ff84`.
The captures used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
The #1038 controls also matched.
[Fixture](rsp.md#rsp-side-512-byte-dma-visibility)

| Arm | Asserted waits, delay 1 | Release to IP2, delay 1, Count | Fixed BUSY pair, delay 21 | Asserted waits, delay 21 |
| --- | ---: | ---: | --- | ---: |
| NOP | 0 | +29 to +38 | `00` | 0 |
| In-page read | 13 | +93 to +102 | `10` | 0 |
| In-page write | 12 | +85 to +94 | `00` | 0 |
| Seam read | 15 | +101 to +110 | `11` | 2 |
| Seam write | 13 | +89 to +98 | `10` | 0 |

The fixed BUSY pair is `11` at delay 1 for every DMA arm. At
delay 47 every arm reads `00` and has zero asserted waits.
At delay 24, the seam read observed `10` or `11` and zero
to two additional asserted waits.
The signed seam-minus-in-page contrast at delay 1 is
+2 asserted reads for incoming DMA and
+1 for outgoing. The corresponding CPU brackets are
−1 to +17 and
−5 to +13 Count. These include the CPU polling aperture.

CPU timing and RSP BUSY behavior have separate score bits.
Calibration saw late in-page writes at +125 to +134 Count
with seven asserted waits at delay 21 and +126 to +134
with ten asserted waits at delay 17. The active timing band
allows up to +152 Count before the final delay. The score
checks early asserted wait counts, one-way BUSY progression,
and the late clear anchor. The middle offsets retain exact
pairs and asserted waits in the trace. All scored payload
words, guards, active terminal cursors, LEN aliases and
raw MI.SP/ACK checks passed.

Later cold and warm shuffled boots captured seam-read IP2 brackets
ending at +154 Count at delays 17 and 24. In both cases the RSP
read BUSY twice and made further asserted reads (14 and 9,
respectively). The complete payload, cursors, guards and interrupt
acknowledgement passed. The earlier seam-read arm accepts an
upper bracket of +154 Count when both BUSY samples are asserted
and the loop recorded further waits.

Both captures used the prior +152 Count bound and flagged its
timing bit. The pre-change cold shuffle used ROM
`ac49719129c63318d6cf28fd9ddb990ebe02a5f7b9c3ec2d6d58cfee1622bff4`.
The all-resident warm shuffle used ROM
`8ed2f15e70c1adcf125b86f74d0f4d128db1d7b633af206f55f4fc5578d068dc`.

An additional exact-ROM cold boot and the targeted #1020
rerun both matched. Boot B's initial #1020 probe detected
mask `0xD` and flagged the P2 reply on all six subsequent
reads. The independent cold boot and #1020 USB rerun each
detected `0xF` and passed all reads. All other prior result
rows reproduced their established outcomes, including the
known X7 #139 difference.
All eight diagnostic build combinations compiled. The host suite ran
75 tests with three skips and no failures. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `a61ad449e07123fd756cfa7e1fff2d5e6eab6aa67efe1f580486ce323506b482` |
| Cold boot B and USB selections | `a95997342c0bf7adf1e6f9ded658857920636e7f1bdc9416f151e6174cee328c` |
| #1020 control boot and USB selection | `9dbcae5fba06bc1b5174cc98e78e8cc6c53b4e2ebd89ebacea3ba763614aed1d` |
| Calibration cold boot B and USB selections | `d1628baa713e35f0f046fb86b413de398ad7011a97442cbcf3bc50df53e44571` |
| Second calibration cold boot B and USB selections | `cb699329d5b53c6e5b4183460194b6703d564847807f094f6663789984aec895` |
| Offline #1038 ares comparison | `357a827f29ab87c0a4683e26efbdd923f46c82ebb206fe7b1fb894d9732cc8cc` |
| Offline #1038 quiet DMA trial | `d58cea18e5596876e366198907414a332716b109c657e7b8553555c715e95bff` |

The raw captures, ROM and timing verifier are archived by ROM SHA-256
under `Accu64Validation/runs`.

## Raw DP timing after a drained ring restart

The #1155 extension matched on two independent NTSC N64
cold boots and their targeted USB reruns. All 16 restart
trials passed the original latch, CURRENT, marker, guard
and ACK checks and the new timing score. The ROM SHA-256
is `73290fc060a177ed952131d1c8e61870e117607b709a6ea1f49e03cd0110c9bb`.
The captures used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
[Fixture](rdp.md#drained-whole-command-ring-restart)

The successor's signed END-to-raw-DP bracket must fit
inside +88 through +192 CPU Count. The range covers the
original hardware observations and the wider reused-START
aperture on this build. The prior list's completion remains
a functional control. The trace preserves signed CURRENT-to-DP
intervals for each reciprocal trial with the same observer.

| Successor | END to CURRENT | END to raw MI.DP | CURRENT to raw MI.DP |
| --- | ---: | ---: | ---: |
| N64 reused START | −4 to +109 | +109 to +177 | +4 to +177 |
| N64 lower START | −4 to +109 | +124 to +152 | +19 to +152 |
| Mupen v27 posted SI, prior ROM | −4 to +57 | −4 to +62 | −57 to +62 |
| Mupen v27 retained renderer, prior ROM | −4 to +57 | −4 to +62 | −57 to +62 |

The two Mupen rows come from the pinned `4B99E856…`
offline receipt. Both recorded MATCH on that ROM. The
new timing comparison applied retrospectively flags all
four successor samples in each variant and yields
`0xF0` with the functional bits clear. The original
intervals include the guest's polling aperture.

Both 811-row cold batches reproduced prior outcomes,
including the known X7 #139 difference. The host suite
ran 75 tests with three skips and no failures. All eight
build configurations compiled. Qualification used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A and USB selections | `089e96007fea35cdf6cf11764e0982a86fa573bdaa1912f40fd1ba70ddaa02c8` |
| Cold boot B and USB selections | `9fa3c8023775c53e170485e5583caec93c971a45d00f92fbb61536c48a3cd2bc` |
| Offline Mupen comparison | `24c6ffcecdc08de328c30cec0a944e8e575866a3932d7c5190f86598f6cdbde0` |

The exact ROM, raw captures and timing verifier are
archived by ROM SHA-256 under `Accu64Validation/runs`.

## Serial 512-byte SP DMA rounds

ID 1038 passed all 56 timed arms and their single-descriptor
probes on two cold NTSC N64 boots and two targeted USB runs.
Both requested controls use cartridge SHA-256
`4b99e856eecbd9d8304990d8e4c4a02186d497e14fd765009ca663008fc7c2fc`.
The captures used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
[Fixture](rsp.md#serial-512-byte-sp-dma-rounds)

| Geometry | Release to BREAK/IP2, CP0 Count | Completed rounds near +2,048 Count |
| --- | ---: | ---: |
| No DMA | +16,934 to +16,949 | 122–125 |
| Read/read, in-page A | +163,165 to +163,235 | 12 |
| Read/write, in-page A | +156,471 to +156,551 | 13 |
| Read/read, in-page B | +163,217 to +163,262 | 12 |
| Read/write, in-page B | +156,470 to +156,551 | 13 |
| Read/read, page split | +167,186 to +167,227 | 12 |
| Read/write, page split | +164,942 to +165,008 | 12 |

Relative to in-page B, the signed split delays were +3,951 to
+3,992 Count for read/read and +8,395 to +8,513 for read/write.
Read/write minus read/read in-page was −6,772 to −6,658 Count
across the two in-page placements. The observed progress uses
the actual Count bracket around the CPU's one checkpoint read.
The separate single-descriptor observer bracketed BUSY within
+4 to +88 Count and clear within +88 to +184. These brackets
include the CPU sampler aperture. All terminal cursors, both
LEN readbacks, payload words, guards and raw SP acknowledgements
passed. The linked RSP program is byte-identical to #1154's
21 words. The test gates the per-arm BREAK ranges and checkpoint
progress independently from the command and data checks.

The motivating Mupen v27 receipt uses the previous #1154 ROM.
Its early RSP progress is a separate overlap observation. The
new fixture measures service with DPC, AI and scanout idle and
preserves quiet CPU Cause polling after the one checkpoint.

## Drained whole-command ring restart

ID 1155 passed all 16 reciprocal pairs across the same two
cold boots and their USB reruns. The long primary consumed
312 bytes from `270000` or `270800` and was acknowledged.
The successor used `270000` to `270038` in both arms.
The newly latched START initially coexisted with the old
END and CURRENT. The post-END snapshot read CURRENT at
`270038` and STATUS `0E8` with raw MI.DP clear in every
successor. Each successor later raised and acknowledged
its own raw MI.DP.
[Fixture](rdp.md#drained-whole-command-ring-restart)

| Successor | END write to terminal CURRENT, Count | END write to raw MI.DP, Count |
| --- | ---: | ---: |
| Reused START | −4 to +109 | +109 to +159 |
| Disjoint lower START | −4 to +109 | +124 to +152 |

The CURRENT lower bracket can fall inside the END write
aperture. The first range painted `07C107C1` and left the
new marker `22232223`. The successor retained the first
marker and painted `F801F801`. The surface guard stayed
`716D9BC3`. The captured q6 renderer comparison motivated
this new whole-command case and is archived separately
from the independent hardware result.

Both 811-row batches reproduced every prior outcome,
including the known X7 #139 difference. The test catalog
gained a report page. One map snapshot moved to the existing
deferred allocation and the large SP I/O trace now allocates
after earlier timing tests. The pilot with early allocation
skipped #1036, and the intervening build affected #1153's
cached shadow timing. One intervening cold boot also recorded
`00010022` at #551. The final catalog passed #551, #1034,
#1036, #1153 and #1154 on both cold boots and retained all
780 SP I/O records. All eight build configurations and the
75-test host suite passed, with three host skips. Qualification
used raw USB.

| Evidence | SHA-256 |
| --- | --- |
| Final cold boot A with USB selections | `e9cf26c2b404c2527fbf7f72c1437d3f76d6d4b19884695baf9285eaf87bad19` |
| Final cold boot B with USB selections | `b6083d907c1ece2f7a5d92739a6e2202f0c866595760989326f132290c4fd516` |
| Cached Cause calibration wire | `4dcb85eed1ffc4bff1ae10094481011e8b7be5b42d2f71c1ea2dd3ea7edbe68a` |
| Motivating #1154 Mupen receipt | `dcbcac6afdd25ea4eda98e295669dc9989f588b3eefe3e505026df85b1778867` |
| Motivating retained renderer receipt | `c5531187889f4c939a718b7ddecbfc0691974f8c2f312d115cc5b0d92ed12407` |

The exact ROM, raw wire captures, pilot runs and signed
verifier output are archived under the final ROM SHA-256
in `Accu64Validation/runs`.

## Paired FR modes for COP1 packing

ID 699 matched on two independent NTSC N64 cold boots and
their USB reruns. The scored ROM SHA-256 is
`b02282cbe8975150e391391b5c95cbdccc30e82ef69fc0953c224e6147994f81`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The two batches
and two targeted runs produced 320 distinct measurements.
[Fixture](cpu.md#paired-fr-modes-for-cop1-packing)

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

## Short SP DMA at matched END deadlines

ID 1154 matched all 32 trials on two independent cold NTSC N64
boots and their targeted USB reruns. The ROM SHA-256 is
`5baf7131931db13a07d92e90c19a86660a303b953a8d9917875c85ca8c52948f`.
The capture used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
[Fixture](rdp.md#short-sp-dma-at-matched-end-deadlines)

The idle-SP replay reached each learned pre-write timestamp
4–6 Count after the paired active arm. Active writes began
4–43 Count after their nominal targets. The final-END write
brackets gave active minus idle of −9 to −1 Count. The SP still
had 630–632 read-only or 604–606 read/write rounds left at the
final offer. Both DMA payloads, end cursors, raw MI acknowledgement
and guards passed. The complete color/depth hashes were
`438D4965/16F0EEC5` in every draw arm.

The table gives signed active-minus-idle Count bounds. Each
arm uses its own final END write bracket as the origin.

| Draw order and SP traffic | Terminal CURRENT | First raw MI.DP |
| --- | ---: | ---: |
| Original, read-only | +112,783 to +112,999 | +112,851 to +112,999 |
| Original, read/write | +111,522 to +111,966 | +111,559 to +111,900 |
| Reversed, read/write | +111,836 to +112,166 | +111,858 to +112,114 |
| Reversed, read-only | +112,324 to +112,683 | +112,377 to +112,616 |

The extra time is already visible at terminal CURRENT. The
separate timing gates allow +100,000 to +125,000 Count for
each contrast. The USB records retain absolute brackets,
launch-relative differences, and both endpoints of every
END write. The motivating ares v20 receipt relates to the
longer q2755 research workload on cartridge `D79FC192…`.
Its matched raw DP difference was −817 to −748 Count
against +105,337 to +106,183 Count on that workload's N64.
Those figures were compared separately from this qualification.

An intermediate build exposed a late first #1153 bulk snapshot
with cold observer code. The final build caches Count and poll
bookkeeping during the wait and schedules that first snapshot
earlier. The END targets and checks are the same. #1153 and all
prior batch outcomes repeated on both final boots. The known
X7 #139 result was retained. All eight build configurations
and the host suite passed, with 75 host tests and three skips.
The calibration boot and both intermediate runs are archived
with the final captures.

| Evidence | SHA-256 |
| --- | --- |
| Cold boot A USB wire, including both selections | `b31d091738f9986d5e64f96ec1bcac9fb510cfd17cb334aa575279abde43c823` |
| Cold boot B USB wire, including both selections | `9a94292e014f274c4c02eca6f8143b9c24a54cd90d3bc69aed3661eacfaee49f` |
| Motivating ares v20 comparison | `f6ee7ac78d2ddc46a36525ee96280e98c0044e82070c7d07491d032a677e8058` |

The ROM, raw captures and signed verifier output are archived by
ROM SHA-256 under `Accu64Validation/runs`.

## SI completion ownership

ID 559 passed all 12 direct-store and restore trials in targeted
USB selections after two independent cold NTSC N64 boots. The
scored ROM SHA-256 is `099a774b8ea0107fb1e5c925f3c2fab83f5d82d9c6bb544808f9a4a22508a482`.
The console used libdragon `e356bf3f56f7`, Expansion Pak, EverDrive
X7 and four neutral controllers. The on-demand sequence stays
outside the cold batch. [Fixture](si.md#direct-pif-write-completion-ownership)

The adjacent write preserved `5AC2B83D` in word one, like the
single-store control. The separated store wrote `A53D47C2`.
Both immediate busy rejection and later ownership have separate
checks. All arms observed the hardware WR64B raw IRQ and restored
all 16 words. There were zero extra IRQs in the 131,072-Count
masked window after final ACK.

The signed brackets below use each WR64B write as origin. Each
difference pairs two arms in the same reciprocal order.

| Arm | WR64B idle | First raw MI.SI | Idle minus single | IRQ minus single |
| --- | ---: | ---: | ---: | ---: |
| Single | +2,645 to +2,907 | +2,645 to +2,907 | Reference | Reference |
| Adjacent | +2,735 to +2,844 | +2,735 to +2,844 | −149 to +177 | −149 to +177 |
| Idle and ACK | +2,758 to +2,907 | +2,758 to +2,907 | −149 to +199 | −149 to +199 |

The motivating Mupen v27 receipt uses `8C0C36C4…`. Its
instrumented base path accepted overlapping direct writes,
then retired a later restore and delivered a stale IRQ with
Joybus idle. The busy-rejection trial rejected the later
`A53D47C2` store and finished without the late-handler crash.
The new #559 qualification uses its own ROM and timings.

## Foreground Z rejection timing score

The #1141 timing extension passed both cold batches and their
targeted selections, with 56 total draw and NOP trials. Surface,
guard and ACK checks passed. The guest score separates the two
signed reject-minus-pass intervals from the absolute raw DP
time and retains the existing signed machine-readable records.
[Fixture](rdp.md#opaque-triangle-opcodes-and-foreground-z)

| Arm | N64 END to terminal CURRENT | N64 END to raw DP |
| --- | ---: | ---: |
| 0F shade pass | +236,193 to +236,485 | +243,699 to +243,952 |
| 0D shade pass | +239,945 to +240,262 | +243,775 to +244,055 |
| 0F textured pass | +236,250 to +236,497 | +243,755 to +244,009 |
| 0F shade reject | +130,548 to +130,728 | +134,665 to +134,841 |
| 0D shade reject | +132,349 to +132,643 | +134,471 to +134,740 |
| 0F textured reject | +130,490 to +130,691 | +134,621 to +134,783 |
| padded NOP | +2,908 to +3,032 | +2,958 to +3,059 |

| Reject minus pass | N64 CURRENT | N64 raw DP | Ares v20 raw DP | Ares retained-Z trial raw DP |
| --- | ---: | ---: | ---: | ---: |
| 0F SHADE | −105,916 to −105,488 | −109,248 to −108,902 | −118 to +70 | −96,965 to −96,777 |
| 0D SHADE | −107,840 to −107,408 | −109,465 to −109,125 | −85 to +88 | −96,937 to −96,764 |
| 0F TEXEL0 × SHADE | −105,956 to −105,664 | −109,298 to −109,062 | −86 to +86 | −96,934 to −96,757 |

The ares intervals come from the archived `91D513AD…` cartridge.
Retaining its modeled Z surface across FullSync recovers much of
the signed rejection contrast with identical measured pixel and
guard witnesses. Applying the new timing checks retrospectively
gives `0x0FFF8000` for the sealed capture and
`0x0FFF8000` for the retained-Z trial. The absolute
DP times and the signed contrasts still fall outside the scored
physical bands in both archived runs.

All prior batch row outcomes repeated on both scored cold boots.
The known EverDrive #139 difference was retained. The host suite
ran 75 tests with three skips and no failures, and all eight
diagnostic configurations built. Qualification used raw USB.
An intervening boot produced no USB bytes and was repeated
using the same cartridge. Its receipt is retained separately.

| Evidence | SHA-256 |
| --- | --- |
| Calibration boot and USB selections | `314ffbd4d42f21cabb0c9faad4fe894c67627109d6da0f232f5c912f45cb0c56` |
| Cold boot 1 and both USB selections | `8ca152da15c9c0e4598555a79ae59cf21f9a878ea886984a62b978da237132d2` |
| Cold boot 2 and both USB selections | `081418844e70f8e46b242ab72ab2a685f53ee3c42f5fc73ec932c5ec5660e1f0` |
| Archived Mupen SI receipt | `4fb1ff746c3ef54da6e46a5f775179d43c5f9a50aa320a9c1286d08752c9ed74` |
| Archived ares foreground-Z receipt | `2dc91fbe2bca077f2add45d36c19d0bc3f6f3d0e177d920427511d6fd78aded2` |

The exact ROM, raw captures and signed reports are archived by
ROM SHA-256 under `Accu64Validation/runs`.

## DPC command admission during the bandwidth window

The extended #1023 passed two independent cold NTSC N64 boots
and a targeted USB rerun after each boot. The exact scored ROM
SHA-256 is `3c2da6c7572f0eb54de5a84f1bb4568e9855f24271dce89cfea2030534f07fb5`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The four batches
each ran the original 12 bandwidth trials and four additional
observer trials. The existing CPU checksum, SP cursor and
transfer arithmetic, final DMEM payload, framebuffer and DP
acknowledgement checks passed.
[Fixture](rsp.md#dpc-command-admission-during-the-bandwidth-window)

The archived `bb5c1727…` ROM observed CURRENT at START with
STATUS `1A8` in all 32 SP-active edges and CURRENT at END with
STATUS `068` in all 16 SP-idle edges across its two cold boots.
Calibration of the new build observed a fetched prefix of
`+0x50` or `+0xA0` while SP was busy. The scored build accepts
an aligned cursor inside the submitted range with DMA_BUSY set
and MI.DP clear for each active window edge. The idle control
requires terminal CURRENT, clear DMA_BUSY and clear raw MI.DP
at the same edges.

| Scored arm | CURRENT minus START across all window edges |
| --- | --- |
| SP active, CPU parked | `+0xA0` (32) |
| SP active, CPU reading | `+0xA0` (32) |
| SP idle, CPU reading | `+0xE8` (32) |

The separate paired observer retains these signed CP0 Count
brackets relative to the DPC END offer. Both arms use launch
halfline 192. All eight SP-active runs observed both BUSY edges,
the incomplete cursor late in the window and its later advance.

| Observed edge | SP active | SP idle |
| --- | ---: | ---: |
| SP BUSY rise | +2 to +243 | No edge |
| SP BUSY drain | +30,957 to +35,020 | No edge |
| first CURRENT advance | −28 to +243 | −6 to +83 |
| CURRENT at END | +30,957 to +35,020 | +11 to +359 |
| raw MI.DP | +300,101 to +326,729 | +269,274 to +269,673 |
| resumed CURRENT | +30,752 to +35,020 | No edge |

First CURRENT advance minus SP BUSY rise was −243 to +191 Count.
The two sampling apertures overlap, leaving first fetch and
DMA onset order unresolved. The last incomplete
cursor with DMA_BUSY and SP BUSY set was sampled
+30,752 to +34,752 Count after the END offer.
Resumed CURRENT advance minus SP BUSY drain was
−391 to +391 Count. These brackets include observer traffic and
sampling width. The timing data is separate from the admission gate.

The analogous #1035 pre-release samples on the same cartridge
read `319E68/060` (8), `319E68/068` (8), all with MI.DP clear.
That fixture retains its own launch timing and witnesses ingress
already finished before SP release.

Both provisional ares v20 modes in the archived same-ROM audit
reported END/`068` at every #1023 arm edge. Applying the current
admission check to those captured registers yields `0x08000000`
for each mode. The archive distinguishes this retrospective
check on the pinned `bb5c1727…` packets from the new ROM's
hardware qualification.

The prior-row outcome changes were none on boot one and #1137 on boot two.
One #1137 first-extension sample read `270058/1E8` inside
the +8 to +50 Count aperture. The prior #1153 qualification
captured another incomplete prefix in that aperture. The
existing #1137 check is unchanged.
The compact snapshot placement restored #1153's cold result
and both dedicated USB reruns passed. The original #1153
guest and scorer are unchanged.
The known EverDrive #139 outcome was retained. All eight
diagnostic combinations built and the host suite ran 75 tests
with three skips and no failures. Qualification used raw USB.

| Capture or receipt | SHA-256 |
| --- | --- |
| Calibration boot and USB rerun | `5da1eaf5c4487e3048988ca83d4665e6b9953d359de3fe5197e905262d55d3ea` |
| Cold boot 1 and USB rerun | `578f722adb6e844d694c18d38df6bd151632de28dd01f375e04f60a1f76d33bc` |
| Cold boot 2 and USB rerun | `0992cb28b7adbb27a57b95c46d860a53b8f8b006c8dd39123c931dada19cc09b` |
| Prior N64 verification | `7df88b1aea2ae876b5385017e522ca997d91a6598e65ea0ad7680084255be51d` |
| Provisional ares mode 4 receipt | `683eecbbfacfcc12922c3f3702c1747233baeadd6e83134a8c5d4611f2247fbb` |

The exact ROM, raw captures, signed analysis and source provenance
are archived by ROM SHA-256 under `Accu64Validation/runs`.

## CPU work at paced END deadlines

ID 1153 matched all 40 trials across two independent cold NTSC
N64 boots and two same-boot USB reruns. The exact scored ROM
SHA-256 is `8c0c36c49889168665d02591ec6b2a61c8d9c2f2d4da0e1e21bb179fa78bc5c5`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Every run covered
all five arms in forward and reverse order. The full color and
depth hashes `438D4965/16F0EEC5`, interior words, guards, terminal
cursor and DP acknowledgement passed throughout.
[Fixture](rdp.md#cpu-work-at-paced-end-deadlines)

The first END follows a common lead-in. The maximum observed
post-issue lateness was 294 Count. All arms retain Count
brackets and END/CURRENT/STATUS/raw MI before and after the same
ten nominal deadlines. The raw trace preserves every aperture.
Terminal CURRENT and first raw DP have separate brackets.
The intervals in the first table use the actual first END
bracket as their origin.

| Arm | N64 terminal CURRENT | N64 raw DP | N64 CURRENT-to-DP tail |
| --- | ---: | ---: | ---: |
| bulk MI | +236,680 to +236,994 | +244,180 to +244,475 | +7,434 to +7,549 |
| cached shadow | +236,936 to +237,127 | +244,424 to +244,648 | +7,434 to +7,569 |
| paced | +240,836 to +241,197 | +248,338 to +248,697 | +7,453 to +7,567 |
| register shadow | +236,653 to +237,046 | +244,172 to +244,527 | +7,434 to +7,569 |
| bulk sparse | +236,624 to +236,811 | +244,123 to +244,291 | +7,433 to +7,568 |

The reciprocal differences below use the common pre-offer clock.
The CPU lookup and issue sums include the measuring instructions.
The lookup sum measures cached schedule reads or register
induction. The issue sum starts after the deadline wait and ends
after the barrier. Bulk MI also polls between landmarks.

| Contrast | N64 terminal CURRENT | N64 raw DP | N64 CPU lookup sum | N64 CPU issue sum |
| --- | ---: | ---: | ---: | ---: |
| Cached shadow minus bulk MI | −248 to +486 | −188 to +507 | +2,510 to +3,250 | +1,660 to +1,714 |
| Paced minus cached shadow | +3,823 to +4,221 | +3,804 to +4,183 | −328 to +378 | +739 to +747 |
| Cached shadow minus register shadow | −12 to +358 | +45 to +360 | +113 to +810 | −23 to +1 |
| Sparse bulk minus bulk MI | −554 to +62 | −496 to +63 | −43 to +0 | −45 to +4 |

The cached shadow-minus-bulk DP envelope spans zero on this workload.
The extra time from paced END writes is already visible at
terminal CURRENT. The CURRENT-to-DP tail intervals overlap
across the arms.
The timer-2755 stream and its signed intervals are archived as
motivation. The authored #1153 workload uses its own geometry and
offer cadence.

The passive ares v20 replay retained the sealed machine objects
and used ordinary neutral frontend gamepads. It stopped in the
earlier memory-map probe on an unmapped RCP access at
`0x04900020` before #1153. The archive retains that log and
the component pins.

The prior-suite outcome differences against the #1152 ROM were
none on the first cold boot and #1137 on the second.
The single #1137 outlier read CURRENT/STATUS `270060/1E8`
in +8 to +50 Count after the first extension issue began.
A separate exact-ROM cold boot and its #1137 USB rerun
both matched the existing check. That cold batch recorded
the previously observed #398 cursor-band outlier, `0x40000`.
Both scored cold batches passed #398. The existing #1137 and
#398 checks are unchanged.
The known EverDrive #139 behavior was retained. The host suite
ran 75 tests with three skips and no failures, and all eight
diagnostic combinations built. Qualification used raw USB.

| Capture | SHA-256 |
| --- | --- |
| Cold boot 1 and USB rerun | `831cfc60281adb4d8f4afe87f9543ac4ce9354b281821455c4f58db326834cee` |
| Cold boot 2 and USB rerun | `839b4100690852c11f4785026dea67ca0c9bdb40eb17da88ff302220f3ba1546` |
| #1137 control boot and USB rerun | `5d3886e1326229afc2bf9b6303048a4583ac6e52f473b4e6541639ea9b2819a3` |
| Ares frontend log | `801701e8d49382b300ed9997ce48393a6c782beed0aea00866c0bc31c0b1f0e7` |
| Timer-2755 ares receipt | `502f223b2791c34b53428b5da83b0af231015e7f2f840c22d6f55357b2601b64` |

The cartridge, raw USB, signed analysis, passive replay and
build records are archived by cartridge SHA-256 under
`Accu64Validation/runs`.

## Shade-only blend at a second width

ID 1152 passed all 32 trials on two independent cold NTSC N64
boots and their targeted USB reruns. The qualified ROM SHA-256 is
`3cc79d7b3687bcce0d7d741fb9c5fdd17cb59ef3b8731e10089993726d451d35`. The console used
libdragon `e356bf3f56f7`, Expansion Pak, EverDrive-64 X7 and four
neutral controllers. One earlier cold calibration and USB rerun
recorded 16 trials before selecting the new width's timing and
color oracles. The same image's #1147 recorded 20 wide trials
across the two scored cold batches.
[Fixture](rdp.md#96-pixel-covered-holdout)

The holdout changes width from 192 to 96 with 80 rows, the same
eight opcode 0C packets and three END targets, and the same
one-cycle RGBA16 mode words and blanked devices. Z stays off.
The first joint sample after the second END retains these
CURRENT/STATUS tuples and counts across all arms:

- N64 `270080/1E8` (32), sampled +4 to +51 Count.
- Ares trial enabled `270170/168` (8), sampled +4 to +52 Count.

The color and timing checks use separate result bits. The
narrow force-only arm's observed hash/upper/lower tuples were
`318D06E5/4C814409/4C814409`, `6AFDBBF5/73817381/73817381`. The ares trial yielded `6ABBE005/54C34481/54C34481`.
Its colors, depth and guards agree between trial settings.
All physical depth and guard checks passed.

The intervals are signed CP0 Count from final END. The same-ROM
ares v20 replay uses the source-identical renderer trial from the
original #1147 receipt, recompiled with its pinned dependencies.
The host adapter reads only guest results. The read-on absolute
DP intervals fit the hardware gate. Read-off DP remains late.
Early CURRENT is still 240 bytes ahead of both scored cold boots
within the same polling aperture. During calibration the console
also reported the earlier CURRENT 270030.

| Narrow arm | N64 terminal CURRENT | N64 raw DP | Ares trial disabled raw DP | Ares trial enabled raw DP | Enabled minus N64 DP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bits clear | +9,840 to +9,942 | +20,542 to +20,686 | +62,216 to +62,252 | +24,179 to +24,215 | +3,493 to +3,673 |
| Image-read | +29,142 to +29,254 | +51,327 to +51,384 | +62,216 to +62,266 | +51,464 to +51,507 | +80 to +180 |
| Force-blend | +9,817 to +9,903 | +20,515 to +20,596 | +62,217 to +62,255 | +24,177 to +24,218 | +3,581 to +3,703 |
| Both bits | +29,124 to +29,273 | +51,310 to +51,426 | +91,039 to +91,089 | +51,460 to +51,507 | +34 to +197 |

| Paired raw DP contrast | N64 192 pixels | N64 96 pixels | Ares trial enabled 96 pixels |
| --- | ---: | ---: | ---: |
| Image-read, force clear | +54,829 to +55,058 | +30,641 to +30,829 | +27,249 to +27,328 |
| Image-read, force set | +54,862 to +54,961 | +30,740 to +30,911 | +27,248 to +27,324 |
| Force-blend, read clear | −50 to +92 | −164 to +44 | −38 to +39 |
| Force-blend, read set | −104 to +80 | −74 to +74 | −47 to +43 |

The hardware image-read contrast at 96 pixels is about 56% of
the 192-pixel contrast at both force-blend settings. Both hardware
force-blend timing contrasts overlap zero. The earlier ares fit
underestimates the narrow image-read contrast despite the close
absolute read-on DP timing. The trial-disabled and trial-enabled
result words are `0xFFF40` and
`0x55F40`. The enabled run misses
early CURRENT in all four arms, read-off terminal and DP timing,
and force-only color.

The 805-row cold batches retained the known X7 #139 result.
All 804 pre-existing row outcomes matched the preceding ROM.
All eight diagnostic build combinations compiled, and the host
suite ran 75 tests with three skips and no failures. Qualification
used raw USB.

| Capture | SHA-256 |
| --- | --- |
| Physical calibration cold boot and USB rerun | `2bea91e7b1fb36be53b2d1b0a5057dc18a5b968188637ed5a36c4b59594dc052` |
| Scored cold boot 1 and USB rerun | `33d7ceae07f95a09c2a5c51aa3d2cd1f7cdb4d8dd91fa4955869dc9fa3d3851c` |
| Scored cold boot 2 and USB rerun | `852ee99b52885824fee40d05fc7257cfe4935917b7ed32ef0c12949ae39ac7cb` |
| Ares trial disabled narrow trace | `9eeaafc2d3995257396bdb96b953056c4bf86de5edc21423d46b24137d28f7a9` |
| Ares trial enabled narrow trace | `c28bd7063178ca463513c5c801ff50dc834cbcc19fd16483c78779e96beafb5a` |
| Original #1147 ares fit receipt | `ac02a4aac1e3e36b9c87313b081ec9de02d1676426a521d4103464ad58da2a64` |

The exact ROMs, raw captures, replay source and component receipts
are archived by ROM SHA-256 under `Accu64Validation/runs`.
Calibration uses `954edabbcca0f76a0abb3649e3f0a43a809be3f23fbec99b8383358437778399`.

## Graphics renderer tail timing

ID 1151 matched all 24 trials across two independent cold NTSC N64
boots and their targeted USB reruns, using ROM
`bb4044c4f8f2e65446d6b735d1330c48c5113193ddfaf50487065e1032097642`.
The console used the pinned libdragon SDK `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The original #1145
ownership records passed on both boots and targeted reruns. USB
verification also checked that running either ID retained the
other ID's trace.
[Fixture](rdp.md#signed-renderer-tail)

The timing envelopes were calibrated from 36 already qualified #1145
trials across three physical cold boots and their reruns. The first
accepted successor sample was +75,104 to +75,971 Count after final
raw MI.SP across both layouts. Terminal CURRENT to raw MI.DP was
+155,271 to +155,824. The standalone #1151 score uses +74,000 to
+77,500 and +154,000 to +157,500 respectively. DP after final SP
is reported separately.

The selected ares v20 replay and original N64 comparison use the
exact #1145 ROM `f1dc295f27ca94425c6f74c44666a1425ee1b3d9fd80d3ea2076e876057af378`. Ares
matched all six ownership, yield and surface trials. Applying the
new timing bounds to those recorded samples flags all four timing
bits (`0x000F0000`). The signed deviations compare ares
with the original N64 samples from that same ROM. The first successor
sample is the first matching joint cursor and state read aperture.

| Arm | Count interval | New N64 #1151 | Exact original N64 #1145 | ares v20 #1145 | ares minus original N64 |
| --- | --- | ---: | ---: | ---: | ---: |
| Linear | Final SP to successor sample | +75,294 to +75,965 | +75,142 to +75,837 | +94,797 to +95,029 | +18,960 to +19,887 |
| Linear | Terminal CURRENT to raw DP | +155,308 to +155,737 | +155,283 to +155,775 | +185,981 to +186,340 | +30,206 to +31,057 |
| Linear | Final SP to raw DP | +230,787 to +231,554 | +230,634 to +231,411 | +280,834 to +281,234 | +49,423 to +50,600 |
| Wrapped | Final SP to successor sample | +75,432 to +75,712 | +75,353 to +75,933 | +94,818 to +95,011 | +18,885 to +19,658 |
| Wrapped | Terminal CURRENT to raw DP | +155,333 to +155,774 | +155,328 to +155,822 | +185,980 to +186,310 | +30,158 to +30,982 |
| Wrapped | Final SP to raw DP | +231,015 to +231,365 | +230,925 to +231,621 | +280,855 to +281,155 | +49,234 to +50,230 |

The 804-row cold batches retained the known EverDrive #139 result.
All 803 pre-existing row outcomes matched the preceding ROM.
All eight diagnostic build combinations compiled. The host suite
ran 75 tests with three skips and no failures. Console qualification
used raw USB.

| Capture | SHA-256 |
| --- | --- |
| New scored cold boot 1 and both USB reruns | `7019467b46a9762dc6519c0883a42ec00b9b9119a22ce8871156f97adc44a271` |
| New scored cold boot 2 and both USB reruns | `44c5c3fd36430907e7bc6ea10c239cd823f2e10ce086fb7d7c697c4f46834991` |
| Pinned ares v20 #1145 receipt | `24acf4349941aacfbc2631c785353ad7461095f325cf28f800873faa52b6fe56` |

The exact ROM, ELF, source, USB traces, pinned replay receipt and
verifier are archived under
`Accu64Validation/runs/bb4044c4f8f2e65446d6b735d1330c48c5113193ddfaf50487065e1032097642/`.

### SP-owned wrap and the opening VI deadline

The three independent cold direct SummerCart64 runs for the
[VI mailbox fixture](#cpu-and-graphics-deadlines-at-a-one-slot-vi-mailbox)
also captured eighteen #1145 and eighteen #1151 trials. All matched.
The nine wrapped #1145 trials sampled START `1FC9D0`, END `1FCA50`
and CURRENT `1FCEC0` just after acknowledging final SP `243`.
STATUS was `768` seven times and `760` twice. Both range-valid bits
were still set and raw MI.DP was clear, with 440 bytes unread in the
upper range and 128 bytes offered to the lower range. The next
ownership observation placed CURRENT in the lower range with both
valid bits clear. Terminal CURRENT, the DP edge and its ACK were
checked separately.

| #1151 layout | Final SP to successor sample | Terminal CURRENT to raw DP | Final SP to raw DP |
| --- | ---: | ---: | ---: |
| Linear END extension | +75,088…+75,915 | +155,288…+155,697 | +230,616…+231,475 |
| Wrapped START/END | +75,330…+75,593 | +155,345…+155,735 | +230,852…+231,194 |

The first wrapped visit in the separate #1145 schedule had a
raw-DP-minus-final-SP interval of +254,927…+255,298 Count.
The later two wrapped visits spanned +230,950…+231,243.
The raw evidence preserves these visits and the independently
scored #1151 ranges.

In the exact SM64 probe `4bca8be5…` at wire q117 and q119, the
N64 measured +380,110 and +429,754 Count between the
final SP observer and the kernel's pre-ACK DP sample. Both final
SP samples held START/END valid with CURRENT in the upper range.
Ares measured +133,729 and +134,273 with the lower range already
near END. Mupen measured +532 and −1,305 with CURRENT at END.
These are game observer stamps that include interrupt entry.
The synthetic wrap tests measure raw MI and the independent VI
mailbox fixture measures the effect of crossing the post deadline.

The supplement at
`Accu64Validation/runs/6001d2fe83c16b3ce6b6957e295f847ce3a48367655c41d866e03aadb0ef9148/q117-wrap/`
verifies the signed intervals from the three archived cold runs and
the matched game receipts from `sc64-f7-q117-graphics.md`.

## Matched wrapping DMEM rows and source

ID 1037 matched on 2 independent cold NTSC N64 boots
and their targeted USB reruns, covering 64 trial arms and 192
signed pairs. The scored ROM SHA-256 is
`bb5c1727fb23295183a673faae458e0ec3fdd819e7d4710f32102c3822aed77a`.
Every boot used the pinned libdragon SDK `e356bf3f56f7`,
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
[Fixture](rsp.md#matched-dmem-descriptor-length-and-source-placement)

The two release-relative Count apertures were +4,073 to +4,572
and +12,236 to +12,752, at VI_CURRENT 194 and 200.
H_START was zero and the prior DP was drained and acknowledged.
All observed DMEM DMA brackets had BUSY set on both sides and FULL
clear, with the source cursors still in the starting RDRAM device.
The terminal cursors, LEN aliases, full DMEM row and pre/post backing
snapshot passed in every arm. Cumulative loads and both source
cursor reads are preserved in the archive.

| Changed variable | Fixed settings | SP bytes at +4,096 | CPU loads at +4,096 | SP bytes at +12,288 | CPU loads at +12,288 |
| --- | --- | ---: | ---: | ---: | ---: |
| Upper CPU − lower CPU | `24F0E8`, 64 rows | −1,152 to +1,280 | +0 to +7 | −1,328 to +1,200 | −3 to +25 |
| Upper CPU − lower CPU | `24F0E8`, 256 rows | −1,152 to +1,152 | +0 to +1 | −1,328 to +1,328 | +0 to +2 |
| Upper CPU − lower CPU | `3C0000`, 64 rows | +8,720 to +10,976 | −22 to −21 | +26,800 to +29,240 | −63 to −62 |
| Upper CPU − lower CPU | `3C0000`, 256 rows | +8,464 to +10,976 | −22 to −21 | +26,680 to +29,240 | −65 to −62 |
| 256 rows − 64 rows | `24F0E8`, CPU `335840` | −1,152 to +1,280 | +0 to +7 | −944 to +1,584 | −1 to +25 |
| 256 rows − 64 rows | `24F0E8`, CPU `535840` | −1,152 to +1,152 | +0 | −944 to +1,712 | +0 to +5 |
| 256 rows − 64 rows | `3C0000`, CPU `335840` | −1,408 to +1,280 | +0 to +1 | −1,664 to +1,288 | −1 to +5 |
| 256 rows − 64 rows | `3C0000`, CPU `535840` | −1,488 to +1,104 | +0 to +1 | −1,536 to +1,152 | −2 to +4 |
| `3C0000` − `24F0E8` | 64 rows, CPU `335840` | −10,792 to −8,360 | +21 to +29 | −28,624 to −26,136 | +62 to +87 |
| `3C0000` − `24F0E8` | 64 rows, CPU `535840` | −920 to +1,336 | +0 | −536 to +1,944 | −1 to +3 |
| `3C0000` − `24F0E8` | 256 rows, CPU `335840` | −11,048 to −8,360 | +22 to +23 | −29,520 to −26,392 | +62 to +67 |
| `3C0000` − `24F0E8` | 256 rows, CPU `535840` | −1,304 to +1,336 | +0 to +1 | −1,176 to +1,560 | −3 to +3 |

The upper CPU buffer increased SP progress and reduced completed CPU
loads with SP starting at `3C0000` at both tested lengths.
At `24F0E8`, the SP-byte placement bounds overlap zero. Fixed-source
length contrasts remain near zero, within the sampling spread of
these runs. These measurements resolve the two tested placements
at the early window with a single CPU schedule.

The calibration ROM scored the complete cold matrix. Its targeted
rerun returned allocation skip 3 while reserving a larger range for
terminal tags. The qualified ROM reserves the upper CPU buffer and
compares DMA output against read-only terminal snapshots.
An intermediate targeted run measured a +24-load near-zero pair.
The final scorer accepts ±32 loads for the near-zero term.
The 803-row cold batches retained the known X7 #139 result.
The existing row outcomes matched the preceding qualified ROM.
All eight diagnostic configurations compiled. The host suite ran
75 tests with three skips and no failures. Qualification used raw USB.

| Capture | SHA-256 |
| --- | --- |
| N64 calibration boot and targeted setup result | `251ba67dd519041d2e6b9bb4ab84dd4b608caadec9f2aeb773099e3910571107` |
| N64 intermediate cold boot and CPU-load outlier | `e2e977b418cd92e7e2f7a3cd4c713cabf95f2420014b55f50d2aff71a0731920` |
| N64 scored boot 1 and USB rerun | `47221748904ce37af4b219c086c9317f5158f32e49d86beb6c2c2b1876f73f6f` |
| N64 scored boot 2 and USB rerun | `23d77d57baae9c0ca5c7d26bf70a2f0ead6215ecf95978a8b9198fa17ac2b093` |

The exact ROMs, ELFs, source patches, build logs, verification scripts
and raw captures are archived under
`Accu64Validation/runs/0fa93ccd419e5f1980b1f13bfe76046ac0a122882f3fb811e77a6a9bf83e7f88/`,
`Accu64Validation/runs/d9646a3299fd1c82b06914955d8dd22e365297d124e960724d3f0acca8400471/`
and `Accu64Validation/runs/bb5c1727fb23295183a673faae458e0ec3fdd819e7d4710f32102c3822aed77a/`.

## Shade-only framebuffer read and force-blend timing

ID 1147 matched on six independent cold NTSC boots and
their targeted USB reruns. Three boots used the scored ROM
`f400d87b89f8a633e84d297e513201040708745d1cf7fe54e9d854f848e332af`.
Two pre-landing boots used
`ab88382959fa93f7461a75c4f862d3087335c54184faf09b103c0e7555ede0b9`. The final cold boot used
`7fec1261cf469f05625c262c8705c9fbf644bb5e36275b95413c9f5ca68306cd`.
The console used the pinned libdragon `e356bf3f56f7`, Expansion
Pak, EverDrive-64 X7 and four neutral controllers. The guest
visited five arms in forward and reverse order, for 120 scored
trials across the cold and targeted sweeps.
[Fixture](rdp.md#shade-only-framebuffer-read-and-force-blend-timing)

The 824-byte list and the 0, 8,192 and 16,384 Count END targets
were the same in all arms. The three addresses were
`270030`, `2701B0` and `270338`. Every terminal read reached
`270338` and observed a fresh raw MI.DP before ACK. The
probe retained CURRENT, STATUS and raw MI around each END.
The input mode words were `00500588` with both bits clear,
`005005C8` for image-read alone, `00504588` for force-blend
alone and `005045C8` with both bits enabled. Z compare and
update were clear in all arms, and the depth plane retained
its fill value through all 120 trials.

These brackets are signed CP0 Count ticks relative to the
final END write. The acceptance sample checks the specified
END with both range-valid bits clear. CURRENT reaching END
and raw MI.DP use independent polls.

| Arm | N64 END accepted | N64 CURRENT at END | N64 raw DP | Mupen v27 raw DP |
| --- | ---: | ---: | ---: | ---: |
| Covered, bits clear | −4 to +54 | +24,354 to +24,475 | +43,778 to +43,935 | −4 to +150 |
| Covered, image-read | −4 to +53 | +58,731 to +58,972 | +98,620 to +98,845 | −4 to +125 |
| Covered, force-blend | −4 to +54 | +24,355 to +24,454 | +43,787 to +43,888 | −4 to +129 |
| Covered, both bits | −4 to +52 | +58,740 to +58,977 | +98,681 to +98,839 | −4 to +159 |
| Zero width, both bits | −4 to +51 | +1,646 to +1,733 | +6,424 to +6,481 | −4 to +106 |

| Paired contrast | N64 CURRENT at END | N64 raw DP | Mupen v27 raw DP |
| --- | ---: | ---: | ---: |
| Image-read on − off, force-blend clear | +34,300 to +34,568 | +54,736 to +55,067 | −154 to +129 |
| Image-read on − off, force-blend set | +34,329 to +34,601 | +54,809 to +55,016 | −133 to +163 |
| Force-blend on − off, image-read clear | −91 to +83 | −101 to +77 | −154 to +133 |
| Force-blend on − off, image-read set | −123 to +211 | −107 to +114 | −129 to +163 |
| Covered − zero width, both bits set | +57,041 to +57,330 | +92,213 to +92,405 | −110 to +163 |

The covered image-read arms still had unread commands from
the first draw group when the final END was offered. The
corresponding read-off arms had already fetched the first
group. Final END acceptance stayed in the same Count aperture.
The force-blend contrast overlaps zero with image-read clear
and with image-read set.

The original force-blend-only color hashes were `38E8B4E5`, `FB29AD75`, and
the upper sampled words were `4C815C41`, `73817381`. Its lower
sampled word was `0B830381` throughout qualification.
The fixed scratch seed supplies the scored upper color word
for that arm. All arms check the depth surface and both guard
words.
[Conditioned force-blend qualification](#force-blend-memory-color-and-first-extension-follow-up)

The sealed Mupen v27 replays on the scored, pre-landing and final images returned
`0x1F`. All five arms reached the final
cursor and acknowledged raw DP. All missed the timing windows.
Its force-blend-only arm also differed at the stable lower
color witness. Both guards and the depth checksum agreed in
every arm.

Three existing timing checks were exercised by the landing
builds. #1146 judges overlap with its original inter-offer band
because the calibration image produced wider MMIO brackets. Its
sealed Mupen v27 control still returned `0x8E8E` on the scored
ROM. #1137 retains the direct ten-qword observation and also
accepts the observed prologue-to-thirty-qword retry sequence.
The second scored boot sampled that sequence twice. One earlier
#398 cursor contrast fell outside its band; the exact-ROM repeat
and both pre-landing boots matched #398 with its original scorer.

The two pre-landing boots and the targeted #1026 rerun reproduced
a late prior-DP bracket of +3,848 to +3,918 Count in one outstanding
arm. The same arm retained the expected terminal cursor, DP ACK
and SI order. The final ROM raises the upper #1026 bound from
3,600 to 4,096 Count, retaining the 2,000 Count lower bound and the
existing ordering, cursor and ACK checks.
The final cold batch and both targeted USB reruns matched #1026
and #1147. Across the 799-row final batch the sole difference
was the known X7 boot case #139.

All eight diagnostic build combinations compiled. The host suite
ran 75 tests with three skips and no failures. The final built
guest and captured ELF agree in all loadable segments apart
from the displayed revision label. Console qualification used
raw USB.

| Capture | SHA-256 |
| --- | --- |
| Calibration cold boot and rerun | `641831804a0d6469bdab26abeb7607923d2a68dcb30a125399a00b06669bd7d8` |
| First scored cold boot and reruns | `ef73372fb84af5a747c98900d78031f56971470be6531ac92528ea8fcb60de19` |
| Second scored cold boot and reruns | `61c72fe4cc4e9887cd68d525a9d6904f3a9edddea585d1a8ca3d14870350a3f0` |
| Third scored cold boot and reruns | `41e5a0bae6e3a5754deb34ad1066107750b8b5af45221f238a57dd2690465936` |
| First landing cold boot and reruns | `02d47d282508af4bb8d7a5b55eb26b9ecc7bd6aee16f95a0d3e4def24858b6a9` |
| Second landing cold boot and reruns | `499073b54db88e1e9b11e12c40e98085f6a2c4fe0de4a1ee0bb6ca8dd818277b` |
| Final cold boot and reruns | `74ee11d9ca8ad1c78caeedfcd71ce94f9b921b613166b2a2b13a10a879f111f5` |
| Scored ROM sealed Mupen v27 #1147 trace | `fe3a9e279b8102d3441032ffd946aa0ccb34fdd090f4e091b1de10eea16259a2` |
| Pre-landing ROM sealed Mupen v27 #1147 trace | `062d2a3436db78792785749e903b92686994a3c964a4d7e68a24250e8e12d753` |
| Final ROM sealed Mupen v27 #1147 trace | `062d2a3436db78792785749e903b92686994a3c964a4d7e68a24250e8e12d753` |
| Sealed Mupen v27 #1146 control trace | `080e640ed0afd22d7e01f18464820f034f2048d43910ca705686d2f8971879f9` |
| Reference lock | `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d` |

The exact ROMs, ELFs, raw captures, verifier and reference
component receipts are archived under
`Accu64Validation/runs/c0018a57f1e54f8bfa835d26fe46a77fdd1a937e974946344b4a9799c50099fb/`,
`Accu64Validation/runs/f400d87b89f8a633e84d297e513201040708745d1cf7fe54e9d854f848e332af/`,
`Accu64Validation/runs/ab88382959fa93f7461a75c4f862d3087335c54184faf09b103c0e7555ede0b9/`,
and `Accu64Validation/runs/7fec1261cf469f05625c262c8705c9fbf644bb5e36275b95413c9f5ca68306cd/`.

## Graphics RSP startup and short END offers

ID 1146 matched on two independent cold NTSC N64 boots and
both targeted USB reruns. The scored ROM was
`b8574070f0de9bc2825edfeecd862e80f24b51716c8a6cc7bfe3539be4e1c67b`, using
libdragon `e356bf3f56f7`, an Expansion Pak, EverDrive-64 X7 and
four neutral controllers. Each sweep ran three reciprocal pairs.
All 24 trials completed with the same checksum, both guards,
the expected DMEM window and both acknowledged interrupts.
[Fixture](rdp.md#graphics-rsp-startup-and-short-end-offers)

The completed range read `0D5480/0D5488/0D5488/080`
in START, END, CURRENT and STATUS. The first new START read
`0D5490` with START_VALID set and both old pointers still
at `0D5488`. The CPU then observed END and CURRENT at +8,
+48 and +144. The final DMA cursors were SP MEM `0600` and
RDRAM `0D5480`. The no-DMA arm kept its staged data pattern.

The first calibration measured START with the full joint
sample. The scored fixture retains the tuple and uses a
START-only poll for the first edge. This separates the
startup bracket from the later END and CURRENT observations.
The first calibration ROM was
`d51e6a1d6dc02526b7ba06e4ef95035398f9bf22224aa5b71dbce4658d904536`.

All intervals below are signed CP0 Count brackets. The paired
difference uses reciprocal arms in each sweep. An END-to-CURRENT
interval spanning zero marks an aperture that includes simultaneous
publication at that boundary.

| Interval | No DMA | 512-byte SP DMA | DMA minus no DMA |
| --- | ---: | ---: | ---: |
| Release to START | +1,536 to +1,632 | +1,610 to +1,657 | −22 to +121 |
| START to END +8 | +524 to +793 | +527 to +751 | −247 to +212 |
| END +8 to END +48 | +492 to +960 | +508 to +880 | −445 to +388 |
| END +48 to END +144 | +340 to +968 | +428 to +983 | −538 to +629 |
| END to CURRENT at +8 | −225 to +225 | −177 to +319 | −401 to +496 |
| END to CURRENT at +48 | −243 to +243 | −189 to +189 | −432 to +432 |
| END to CURRENT at +144 | −261 to +261 | −221 to +383 | −482 to +601 |
| Release to raw MI.SP | +3,402 to +3,793 | +3,470 to +3,820 | −323 to +300 |
| Release to raw MI.DP | +3,538 to +4,187 | +3,608 to +3,893 | −563 to +336 |

8 of 12 cold and targeted pairs place the complete
DMA-minus-control startup bracket above zero. The guest's
release-to-START band is 1,280–2,048 Count. Each producer
gap bracket must overlap 300–1,152 Count.

The exact scored ROM on sealed Mupen v27 returned
`0x8E8E`. All six trials preserved the data
and both terminal cursors. Every first sample already had END
at +144. CURRENT was +48 or +144, with no separately observed
pending START or first two END values. The signed startup
interval can span the SP release store bracket on this build.

| Interval | v27 no DMA | v27 DMA | v27 minus N64 no DMA | v27 minus N64 DMA |
| --- | ---: | ---: | ---: | ---: |
| Release to START | −53 to +190 | −9 to +25 | −1,685 to −1,346 | −1,666 to −1,585 |
| START to END +8 | −190 to +190 | −25 to +25 | −983 to −334 | −776 to −502 |
| END +8 to END +48 | −190 to +190 | −25 to +25 | −1,150 to −302 | −905 to −483 |
| END +48 to END +144 | −190 to +190 | −25 to +25 | −1,158 to −150 | −1,008 to −403 |

The calibration batch recorded an early-poll aperture in
#1137 and one long #393 queue trial. Both scored cold boots
and their targeted reruns passed #1137 and #393. The 798-row
scored reports agreed with the previous baseline, including
the known X7 entry result for #139.

All eight diagnostic build combinations and 75 host tests were
checked, with three host skips. The rebuilt guest matches the
scored ELF's loadable segments apart from its revision label.
The qualification uses raw USB captures.

| Capture | SHA-256 |
| --- | --- |
| Calibration cold boot and rerun | `67ce292b6ceb72ed030687978e5d525e6d0176fe130f8aa9ce53be9ac0a2b64d` |
| First scored cold boot and reruns | `be334c3661def99563c4f8acb42c7e0dc529e17af4fd5358f963ea58f8d2908a` |
| Second scored cold boot and reruns | `3e40f837a61e5ec863a4b94ff0fab19dde40934d8b197451461bb2c54938d703` |
| Sealed Mupen v27 startup window | `39b789d6e5ccb990027bd3d37af26a567b6d2de16b6e37cb9620dac893fc8a25` |
| Reference lock | `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d` |

The ROMs, ELFs, raw captures, decoder and native component
receipts are archived under
`Accu64Validation/runs/d51e6a1d6dc02526b7ba06e4ef95035398f9bf22224aa5b71dbce4658d904536/`
and `Accu64Validation/runs/b8574070f0de9bc2825edfeecd862e80f24b51716c8a6cc7bfe3539be4e1c67b/`.

### Separate graphics RSP release-to-START score

The original cold boot and targeted USB packets establish separate
physical Count bands for release to first DPC START. All 24 original
trials overlap the band for their arm. The new guest scores that
overlap in bits 16 and 17 and keeps the signed raw brackets and the
paired DMA-minus-no-DMA interval.

The updated ROM SHA-256 is `d6624346cffb2b164aa8388914c97ba4b4c67abb1f0b8f0b6aacb3771a6be592`.
Two cold NTSC EverDrive-64 X7 boots with four neutral controllers
and three targeted RUN 1146 repeats per boot passed all 48 trials.
Each emitted START result was recomputed from the raw release and
START-only stamps. The existing payload, cursor, offer and interrupt
checks also matched.

| Capture | No DMA, Count | Single 512-byte DMA, Count |
| --- | ---: | ---: |
| Original cold and targeted envelope | +1,536 to +1,632 | +1,610 to +1,657 |
| Updated cold envelope | +1,534 to +1,624 | +1,610 to +1,653 |
| Updated targeted envelope | +1,534 to +1,624 | +1,610 to +1,655 |

Recomputing the new score from the archived provisional v27
redirect-on packet gives `0x20000`. Its three DMA brackets are
`[1530, 1545]` Count, with a signed native-minus-N64
envelope of −127 to −65 Count. All no-DMA START brackets
overlap the control band. The original aggregate was `0x0000`.

The same pinned trial replayed the updated cartridge directly.
It returned `0x20000` with DMA START at +1,530 to +1,546
Count and existing result bits `0x0000`.

| Capture | Raw SHA-256 |
| --- | --- |
| Updated N64 A | `e79e4d1c1e720c232fc8e7d2019e47c45d7b6128dec485e5785ef4ab1cea5e76` |
| Updated N64 B | `3bcfcb443e294c7b6a229ecd4cdd05d550cf84d95acd6fda3c873e4c602664f7` |
| Updated v27 redirect-off | `df0e16586cd2f4fb973912f81800d847bfd2b31a7f61c4655954ece1be0bb8b8` |
| Updated v27 redirect-on | `5d048f5262c90344f826a8bed26f4234c789c2c4ccd56b0e4959666d7770531d` |

The updated archive is indexed by its ROM SHA-256. The original v27
receipt and both original native packets are retained there.


## Graphics RSP yields with a live list wrap

ID 1145 passed on three cold NTSC N64 boots and targeted USB
reruns with an Expansion Pak, EverDrive-64 X7 and four neutral
controllers. Two boots used ROM `bb7a04d3077078ebe34221619d069ade3d04545cceabf84272de65150af40a20`.
The landing boot used ROM `f1dc295f27ca94425c6f74c44666a1425ee1b3d9fd80d3ea2076e876057af378`.
Each sweep covered six reciprocal linear and wrapped trials.
All 36 trials matched the three graphics SP events, two audio
SP events, final surfaces and DP acknowledgement. #381 matched
on each cold boot and its targeted rerun.
[Fixture](rdp.md#graphics-rsp-yields-with-a-live-list-wrap)

The first yield showed unread old range data in both arms.
START was `31CDD0`, END was `31D078` and CURRENT was `31CEC0`
through all three cold captures and their targeted reruns.
After the second graphics segment the lower START offer read
`31C9D0 / 31CA00 / 31CEC0` in START, END and CURRENT. After
final SP the wrapped arm still held `31C9D0 / 31CA50 / 31CEC0`
with both valid bits (STATUS `768` or `760`). The lower range then took CURRENT,
and raw MI.DP first appeared after the drain with both valid
bits clear. Linear END moved to `31D0F8` without a pending
START. All 36 trials read `9C679C67` above the boundary and
`BDE7BDE7` in the successor's band. Each also sampled both
audio releases and acknowledgements.

These signed Count intervals start at the raw final graphics SP
bracket. The first successor sample is the first joint cursor
and status observation with both valid bits clear and CURRENT
in the successor. Its sample aperture and the terminal-CURRENT
transition are retained separately.

| Arm | N64 successor sample | N64 terminal CURRENT | N64 raw DP | v27 raw DP | v27 minus N64 raw DP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Linear | +75,104 to +75,902 | +75,104 to +75,974 | +230,596 to +231,455 | −3 to +752 | −231,458 to −229,844 |
| Wrapped START | +75,349 to +75,971 | +75,271 to +76,154 | +230,925 to +231,661 | −3 to +636 | −231,664 to −230,289 |

The first graphics release to raw SP was +6,119 to +6,303 Count
and raw final SP was +31,138 to +31,507 Count from launch.
The paired hardware wrapped-minus-linear raw DP tail spans
−465 to +1,017 Count. The result scores backlog, pending
ownership, handoff, final payload and IRQ/ACK order. It retains
the timing variation without using the motivating game's drain
time as a threshold.

The sealed Mupen v27 replay uses the exact landing ROM and four
neutral controllers. It produces the matched colors and all
five SP events, with final DP clustered around final SP. At
the first yield CURRENT is already `31D078` in both arms.
In the wrapped arm it reaches `31CA00` by the second yield
with neither range-valid bit set, so this schedule gives the
native build no old-range backlog to hold the new START.
#1145 reports `0x2C24`. The linear arm
reports missing backlog and DP order, and the wrapped arm adds
missing pending ownership.

The first image exposed two sampler apertures in earlier
regressions. #1137 could catch the prologue CURRENT and then
read CMD_BUSY set. It now retries this combination inside
the same certified Count window and still requires the
`270078/1E8` pair. #1144 could catch the old CURRENT with
DMA_BUSY set in the first frozen END sample. It still
requires the new cursor during the hold before thaw.
Both controls matched on the landing cold report and targeted
reruns. The 797-row landing sweep preserved the earlier
outcomes apart from the known X7 #139 entry difference.

The console captures used the pinned libdragon `e356bf3f56f7`.
All eight diagnostic build combinations and 75 host tests were
checked, with three host skips. The rebuilt guest's loadable
segments match the landing capture apart from the revision
label. Qualification used raw USB.

| Capture | SHA-256 |
| --- | --- |
| First cold boot and USB reruns | `b654390a4a2376fed35dfa67ac65ec269b8cc0c786702796b9c62f2428db4d72` |
| Second cold boot and USB reruns | `be30d8ae1ddf8a949e5086171596495ad0811c787f88bbb03c5a13f170765e8b` |
| Landing cold boot and USB reruns | `5b31c9c79606536d403826fe5157cbce6e391d111eb6dcc7fbae4148145dcae2` |
| Landing sealed Mupen v27 trace | `b6e0383a36ea461d215492f717b6b50f775196acfb95a86b3aad47665066541e` |
| Reference lock | `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d` |

The exact ROMs, ELFs, input fixture, raw captures, verifier and
component manifests are under
`Accu64Validation/runs/bb7a04d3077078ebe34221619d069ade3d04545cceabf84272de65150af40a20/`
and `Accu64Validation/runs/f1dc295f27ca94425c6f74c44666a1425ee1b3d9fd80d3ea2076e876057af378/`.

## Frozen END-only extension after CURRENT reaches END

ID 1144 offers #1137's prologue and first work group at the
same addresses and first two Count targets. One START opens
the list. When the guest proves CURRENT equals the accepted
old END at `270310`, it either freezes at the first proof
or waits 16,384 additional Count. The single FullSync
successor extends only END to `270318`. The SP stays halted
and the RDP runs after VI is parked and AI is idle.
[Fixture](rdp.md#frozen-end-only-extension-after-current-reaches-end)

The scored ROM, SHA-256 `6608e88942b6413dbafbc14e52dda0924d482487041e8f4936c59d3462e83171`, passed #1137 and
#1144 on two independent cold NTSC boots and targeted USB reruns
with the Expansion Pak, EverDrive-64 X7 and four neutral controllers.
The final integration ROM, SHA-256 `ca39f8c0567d235ba0faab60bb0ef3da51a99c504075c962366b623ae61db1a5`, passed
the same checks on two more cold boots. Each cold batch contained
796 rows. The six #1144 trials per sweep used reciprocal order.
All 48 trials completed with the expected surfaces, guards and
separately acknowledged raw DP. OBS was unavailable. The USB
wire and decoded brackets preserve the qualification evidence.

The first scored ROM also exposed a #1140 lower timing bracket
that opened seven Count below the padded NoOp band. Its fixed
CURRENT snapshot proved the range was still outstanding above
the band's lower limit. The landing scorer uses that sample to
tighten the bracket. #1140 matched on the final cold report and
targeted rerun. One landing cold boot received a no-response
packet on port 2 in the seventh trial of #558, the four-port reset test.
The same ROM passed #558 on its next cold boot and targeted rerun.
The known X7 #139 difference appeared in every cold batch.

These snapshots read END, CURRENT, STATUS and MI in order.
The table gives CURRENT / STATUS with the raw MI.DP bit clear.
After the END-only write all three arms read END at `270318`.

| Observation | #1137 backlogged | #1144 first observed old END | #1144 settled old END |
| --- | --- | --- | --- |
| Immediately before FREEZE | `2702A8 / 160` | `270310 / 0E0` or `0E8` | `270310 / 0A8` |
| After frozen END-only offer | `2702A8 / 162` | `270318 / 062` | `270318 / 0E2` |
| Held FREEZE | `2702A8 / 162` | `270318 / 062` | `270318 / 0E2` |

The first-fetched arm read an intermediate late depth word
`1F801F80` before and during FREEZE. The settled arm read the
final value `1E801E80` at that pixel in both samples. Both
reached the same final depth and color hashes after thaw.

The timed ares v20 trial was passively captured on the exact
scored ROM before the later SI portion of the batch. It matched
the first-fetched `270318/062` held state. In the settled arm
its held CURRENT was correct and STATUS was `0A2`, with
CMD_BUSY clear. #1144 reported `0x0800` for that arm. Its late
depth sample remained `FFFCFFFC` through the hold in both arms.
The final surface hashes and guards agreed after FullSync.
The two feature settings, with and without the held-retirement
busy option, produced byte-identical packets on the first
scored ROM. The integration ROM kept the same register, Count and
result readings in both settings and had one differing late-depth
sample. On that ROM one of the three settled held reads showed the
final word and the other two still showed the clear word.

On that same trial, #1137 still matched its scored conditions.
Its CURRENT reached the old END by the frozen status sample
and advanced to `270318/062` after the successor offer. This
is the snapshot sequence that the N64 exhibits after reaching
old END. The silicon #1137 sequence retains the original
backlog and keeps CURRENT at `2702A8` throughout the hold.

Signed intervals are CP0 Count ticks relative to the bracketed
CLEAR_FREEZE write. Negative lower endpoints can result from
the polling aperture.

| Arm | N64 thaw to raw DP | Timed ares trial | Trial minus N64 |
| --- | ---: | ---: | ---: |
| #1137 backlogged | +8,046 to +8,158 | +6,027 to +6,081 | −2,131 to −1,965 |
| #1144 first observed old END | +6,868 to +7,065 | +5,940 to +6,150 | −1,125 to −718 |
| #1144 settled old END | +4 to +401 | −516 to +54 | −917 to +50 |

The hardware old-END offer-to-proof bracket was +7,856 to +8,051 Count
for first-fetched and +7,862 to +8,032 for settled. The lower edge of
the FREEZE write was +319 to +546 Count after the first proof in
the first-fetched arm and +16,555 to +16,593 in the settled arm.

The captures used libdragon `e356bf3f56f7`. Timings, the exact ROM
and ELF, the scored traces and the native component manifests are in
the qualification archives. The final rebuilt ELF matches the
console image's loadable sections apart from the Git revision label.
All eight diagnostic build combinations and the 75 host tests
were checked, with three host skips.

| Capture | Raw SHA-256 |
| --- | --- |
| First scored cold boot and USB reruns | `8b31d1ce441154d7580be2128425b28f991bea2a0cc5bc7a5af18cf0dbe31e2b` |
| Second scored cold boot and USB reruns | `c0ef1aa0ca80ea074afeabd398ca267cd07d9571b427595517e708bf3228a1d0` |
| First landing cold boot and USB reruns | `4a0ed0ca0e8b18d2707c9ae1f000481a9946b8c6574f770d6642b7c59a0feee5` |
| Second landing cold boot and USB reruns | `c33e59feaad7f40d0b98977e8b7b87605457e711e3f88346cbdaaf8b010cc9e5` |
| Scored ROM, timed ares trial with either busy setting | `88f48dba45410e459891877c14580a3083c467e114349a3376010e86af5c0835` |
| Landing ROM, timed ares trial | `c3d01635fbf23ee25acaa1f974da170d65f79736f2e682ed65f814dd7303a7ab` |
| Landing ROM, timed ares trial with held-retirement busy | `38f676f3d6ceb04acc99413c3da90a9b22d86883e30965f3aae24e5d8d17e9a1` |

`Accu64Validation/runs/6608e88942b6413dbafbc14e52dda0924d482487041e8f4936c59d3462e83171/` contains the scored and calibration evidence.
`Accu64Validation/runs/ca39f8c0567d235ba0faab60bb0ef3da51a99c504075c962366b623ae61db1a5/` contains the final integration evidence.

## Cached LD to cached or uncached SD

ID 858 matched on two cold NTSC N64 boots and both targeted USB
reruns using an Expansion Pak, EverDrive-64 X7 and four neutral
controllers. All 160 samples completed with the expected last
word, full readback, unchanged source and guards. Both 777-row
cold batches preserved the earlier outcomes apart from #1137,
which changed from the preceding ROM's timing difference to a
match. OBS was unavailable during calibration. The captures retain
the raw USB packets and separate Count and VI observations.
[Fixture](memory.md#cached-ld-to-cached-or-uncached-sd)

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

## Rapid controller polling and optional SI fixtures

The new SI cases passed original-console holdouts on three NTSC cold boots
with an Expansion Pak, EverDrive-64 X7 and four Teensy responders. The
scored ROM is
`5ee840f80a15b2e545d0d705cde4e973d5bdbe6c7d1e8a9e44a5d261fb018c71`,
build label `648da52`, using libdragon `e356bf3f56f7` on main `d52861a`.
The default image remains equivalent apart from the displayed Git label.
[Cases, calibrated bounds and complete qualification](si-fixtures.md#landing-on-current-main)

All five rapid-polling cases passed startup, two ordered reruns and three
shuffled batches with nonneutral sticks. Settled INFO preflights also
removed the #529 transient-absence mismatch seen in the earlier shuffle
controls. The on-demand checks passed both unchanged short-cell profiles,
all 15 2.3 µs presence masks, partial-population 3 µs requests, individual
ports, neutral data, CRC32 replies, RX bounds and missing-fixture controls.
There are 59 complete 794-row reports; two incomplete USB reports were
excluded and their checks replayed with the corrected local capture helper.

The whole suite is not clean: #139 and #544 remain non-passing at startup;
warm runs add resource skips #396/#1036, a #1292 cart-write difference and,
in the two ordered reruns, #1137's first-extension pair failure. These
issues remain visible to the checker and are not accepted as passes.
OBS was unavailable. Standard Teensy firmware was restored after each job.
All 75 host tests and each commit-boundary build pass, including individual
AI-setup, CPU-traversal and frozen-RDP diagnostic builds. All fixed RDRAM
fixture addresses are preserved. Firmware and hardware tools stay local.

## Penultimate 0D padding placement

ID 1143 passed two cold NTSC N64 boots and their targeted
`RUN 1143` reruns using an Expansion Pak, EverDrive-64 X7 and
four neutral controllers. All four sweeps matched all 36 trials.
Both 717-row cold batches preserved all 716 earlier outcomes,
including #1135, #1136 and #1137. OBS was unavailable. The raw
USB captures include all timing and state witnesses.
[Fixture](rdp.md#penultimate-0d-padding-placement)

The two cold boots and the native comparisons below used ROM SHA-256
`4fd230d181ced81d68e750fe7da05f8d925fc1b39a2ec50922bde7639e65dec6`.
The ROM carries the base label `20bc082` and was built with
libdragon `e356bf3f56f7`. All arms used the 11,952-byte #1136
display list at `270000` and matched the color and depth hashes,
outside guards, terminal cursor and raw DP acknowledgement.
Paced submissions set final END at the +139,264 Count target.

Each range includes the launch and polling apertures. The
signed columns pair each position with zero moved NOPs within
the same schedule, boot, batch and sweep direction. All values
are CP0 Count ticks.

| Schedule | NOPs moved | Final END to CURRENT=END | Final END to raw DP | Signed CURRENT | Signed raw DP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Paced | 0 | 109,785…110,590 | 113,602…114,363 | — | — |
| Paced | 1–4 | 109,674…110,305 | 113,490…114,100 | −774…+169 | −753…+126 |
| Paced | 5–8 | 106,002…106,450 | 113,485…113,913 | −4,584…−3,384 | −874…+285 |
| Bulk | 0 | 241,584…241,877 | 245,378…245,649 | — | — |
| Bulk | 1–4 | 241,557…241,935 | 245,333…245,708 | −306…+266 | −286…+268 |
| Bulk | 5–8 | 237,833…238,214 | 245,315…245,722 | −4,005…−3,417 | −271…+299 |

Five was the first placement with early terminal CURRENT in
both schedules on both boots, including both sweep directions
and both targeted replays. The raw-DP ranges overlap. The
CURRENT-to-DP interval spans 3,696–3,870 Count at placements
zero through four and 7,409–7,587 at placements five through
eight. Final END acceptance was bracketed within 54 Count paced
and 95 Count bulk. With all eight NOPs moved, the cursor reaches
the end of the shifted triangle within −13 to +136 Count of
terminal CURRENT, measured as terminal minus packet. The
negative bound comes from overlapping observation apertures.
The archive retains those two brackets
and the sampled CURRENT, END, STATUS and MI separately. The
guest scores the schedule, completion and render witnesses.
The timing differences describe the tested workload.

Selected Mupen v27 reached all 36 arms with matching witnesses
and had no distinct NOP-placement step. With the retained
Angrylion work pricing enabled, both settings preserved #1135
and #1136. Toggling only the experimental opaque lookahead
produced the early terminal CURRENT step at three moved NOPs
in both schedules, with raw DP within 62 Count of the
zero-moved arms. The lookahead trial still reached terminal
CURRENT and raw DP earlier than silicon. At five through
eight moved NOPs the trial's CURRENT offset from zero was
−3,288…−3,206 Count paced and −3,310…−3,185 Count bulk.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `14574cbfb679856a38cb9c8562b795e349ebdcb587330c94d8b835b85f99c5ff` |
| N64 boot B USB | `790a949189ae6b0af731bf20724be45dd81a281534bccd73ee87c50e83980155` |
| Selected Mupen trace | `fbbec3c5c9ef14cd8eb999015334347fd147ca11d1834d4e4477075a5a945557` |
| Angrylion work pricing | `6be636ccea7bbc60ea2a7150dd19e22173092351adf57c73f26d51d48591f609` |
| Angrylion work pricing and lookahead | `7b1d227d0eaee24d1bcb51a54f19f06b83415bd0e4e7362f63b924a9a75f4cc4` |

The original ROM and ELF, wire captures, data verifier, and
native comparison with exact lock and component hashes are in
`Accu64Validation/runs/4fd230d181ced81d68e750fe7da05f8d925fc1b39a2ec50922bde7639e65dec6/`.

The combined ROM with the landed memory-map changes used
SHA-256 `caf7071d9898ed1598ba8007957647585f60d7d7079509468125368cf9d34cc6`.
Its 776-row cold batch and targeted rerun passed all 72 #1143
trials. The step again began at five NOPs. The signed CURRENT
differences at positions five through eight were −4,685…−3,503
Count paced and −3,893…−3,465 bulk. The raw-DP differences
were −953…+143 and −157…+291 Count, respectively.

The combined cold batch retained #1135 and #1136 and recorded
the known X7 #139 difference. Compared with the qualified
775-row memory-map batch, #398 changed to a match and #1137
still differed, with `0x8000` in place of `0x0080`. The combined
ROM, ELF and raw USB capture are archived under its SHA-256.
Its raw USB SHA-256 is
`120ddc7b6b8f9c7023bc858bcd0b68108f57c1cd528c69b43da424540f9f22af`.

## AI promotion and VI with CPU delivery enabled

The extended #1235 passed on two cold NTSC N64 boots using an
EverDrive-64 X7, Expansion Pak and four neutral controllers.
The cold report kept all 716 outcomes from the prior ROM.
The two targeted runs retained the original natural-wrap
witnesses and completed all eight promotion trials. Each boot
also took the expected BREAK after the fixture restored the
original vector word. OBS was unavailable. Raw USB and signed
brackets are retained.
[Fixture and controls](cpu.md#ai-promotion-and-the-first-cpu-interrupt)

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
[Fixture and controls](cpu.md#vi-field-and-line-irq-cadence-across-count-rollover)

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

## AI DMA continuity with CPU interrupts masked

ID 420 passed all 24 trials from two independent cold NTSC N64
boots and their targeted reruns. The boots used an Expansion Pak,
EverDrive-64 X7, and four neutral controllers. OBS was unavailable.
USB reports and wire captures were retained. Both 715-row batches
had 280 exact matches, 265 observations, 145 timings in range,
one expected BREAK, the known X7 #139 difference, and 23 planned
skips. All 714 earlier outcomes matched. The expected BREAK moved
from `0x800142B0` to `0x80014FE4` with the code layout. The
archived ELF disassembly verifies both locations.
[Fixture and controls](ai.md#dma-continuity-with-cpu-interrupt-delivery-masked)

The scored ROM SHA-256 is
`29214bb66b5a249dac1fe2754d46397f0e7f484f6f0e15ea3c3c5682206458fa`,
built from `4463b67` with libdragon `e356bf3f56f7`.

Each arm offered 1,024 and 1,536 aligned bytes at DACRATE 1520.
Only AI was enabled in MI, and CPU Status.IE remained clear.
Both descriptors were present at admission and the initial raw
bit cleared on the first ACK. FULL cleared and the second
descriptor was advancing at the +540,000 cutoff. After promotion,
raw MI.AI remained pending through DMA drain and cleared on the
final ACK. The CPU-work arm kept the same endpoints and ran
cached arithmetic across the +260,000 to +540,000 gap. The
rollover arm crossed Count zero during that gap with the same
FIFO transition.

| Checkpoint (Count) | Observed AI_LEN (bytes) | Signed from nominal (bytes) | CPU minus quiet (bytes) | Rollover minus quiet (bytes) |
| ---: | ---: | ---: | ---: | ---: |
| +20,000 | 952 to 960 | −16 to −8 | −8 to +8 | −8 to +8 |
| +140,000 | 624 to 632 | −16 to −8 | −8 to +8 | −8 to +8 |
| +260,000 | 296 to 304 | −16 to −8 | 0 to +8 | −8 to +8 |
| +540,000 | 1,072 | −16 | 0 | 0 |
| +720,000 | 576 to 584 | −16 to −8 | 0 to +8 | −8 to +8 |
| +880,000 | 144 | −16 | 0 | 0 |
| +1,060,000 | 0 | 0 | 0 | 0 |

The sampling aperture was 41 to 43 Count. The initial LEN was
1,008 to 1,016 bytes. CPU-work trials performed 497,344 to 497,472
dependent additions in the gap. The first post-wrap sampling
aperture opened 15,720 to 15,721 Count after zero.

The gate permits a 48-byte difference from the nominal sample
clock for active checkpoints. The signed values above retain the
physical spread separately. Both locked emulators, Mupen v27 and
ares v20, passed all six arms on the exact ROM. The native packets
and component identities are retained.

An initial calibration boot rejected a conflicting MI command
at setup. The next two cold boots had the correct mask and passed
the progression and drain checks. Their first LEN read could
already be 1,008 bytes, so the final fixture accepts up to two
eight-byte beats of early progress. The calibration ROMs and
captures are retained separately from the final scored trials.
IDs 418 and 419 remain in the optional diagnostic build.
All eight combinations of the three diagnostic build flags fit
the original RAM budget.

Exact ROM, wire captures, native packets, and signed brackets
are indexed under
`Accu64Validation/runs/29214bb66b5a249dac1fe2754d46397f0e7f484f6f0e15ea3c3c5682206458fa/`.
The earlier-outcome baseline is
`Accu64Validation/runs/32123168487d6d9251bba8a0c4b050156d29234fd959ac3522285a6f39382fa0/boot-a/console.txt`.

## FullSync interrupt publication to CPU Cause

ID 1142 passed all 32 trials across two independent cold N64 boots
and their targeted reruns. Both boots used the NTSC console,
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
Both 714-row cold batches matched all 713 earlier outcomes.
The batches had 279 exact matches, 265 observations, 145 timings
in range, one expected BREAK, the known X7 #139 difference and
23 planned skips. USB reports and wire captures were retained.
OBS was unavailable.
[Fixture and controls](rdp.md#fullsync-interrupt-publication-to-cpu-cause)

The ROM SHA-256 is
`32123168487d6d9251bba8a0c4b050156d29234fd959ac3522285a6f39382fa0`,
built from `210ae11` with libdragon `e356bf3f56f7`.

CPU Status.IE stayed clear. The only enabled MI source was DP.
Each draw and no-draw list ran with DP already enabled and with
DP initially masked. The first bracket with raw DP high on both
sides of Cause always found IP2 high when DP was enabled. The
masked trials held raw DP pending and IP2 clear before the
mask write. Both bits cleared on ACK. All trials matched terminal
CURRENT, full color and depth hashes and the two guards.

The raw DP sampling aperture was 14–15 Count. The interval
bounds include the time between polls and the surrounding MMIO
writes. Each signed publication interval is relative to raw DP
if already enabled, or relative to the mask write otherwise.

| List and MI policy | END to raw DP (Count) | Terminal CURRENT to raw DP (Count) | Signed IP2 publication (Count) |
| --- | ---: | ---: | ---: |
| FullSync only, enabled | −302 to +108 | −342 to +433 | −355 to +376 |
| FullSync only, masked | +23 to +130 | −70 to +121 | −164 to +18 |
| Opaque draw, enabled | +242,256 to +242,505 | +7,400 to +7,621 | −51 to +161 |
| Opaque draw, masked | +242,618 to +242,775 | +7,428 to +7,582 | −144 to +37 |

The wider first no-draw interval in each run begins at the
pre-submission clear sample. In the enabled draw, the first
IP2 bracket ended within 118 Count of the opening timestamp
of the first raw DP sample. These measurements do not resolve
the edge order within an overlapping bracket.

Selected ares v20 matched all eight trials on the identical ROM.
Selected Mupen v27 reported `0x4080` in #1142. DP asserted in
both initially enabled draw trials and Cause.IP2 stayed clear
through the settled sample. The one-command FullSync and
mask-enable controls passed. The selected emulator's renderer
hashes and ACK controls also passed. A separate Mupen build
with the deferred-renderer trial enabled matched with IRQ
publication enabled and reproduced `0x4080` with publication
disabled. Both settings gave the same raw DP brackets on the
initially enabled draw. Absolute RDP service time remains an
independent measurement.

Exact ROM, wire reports, native component receipts and signed
brackets are indexed under
`Accu64Validation/runs/32123168487d6d9251bba8a0c4b050156d29234fd959ac3522285a6f39382fa0/`.
The earlier-outcome comparison uses
`Accu64Validation/runs/91d513addbc3e418948972ce061188d137bfbdcd83be0115d352f301d04c4f3f/boot-a/console.txt`.

## Opaque triangle opcodes and foreground Z

ID 1141 passed all 112 trials across four cold NTSC N64
boots and their targeted reruns. All boots used EverDrive-64
X7, Expansion Pak and four neutral controllers. Boots A and
D matched all 712 earlier outcomes, including #1135 and
#1136. Their 713-row batches had 278 exact matches, 265
observations, 145 timings in range, one expected BREAK,
the known X7 #139 difference and 23 planned skips.

Supplemental boot B recorded a #1033 port-2 controller
preflight skip (`0x402`). Boot C matched #1033 in its batch
and targeted rerun. It recorded a −97 Count lower contrast
bound on the earlier #1025 case, one Count outside that
case's tight-poll window. Boot D matched #1025 in its batch
and targeted rerun. The raw USB captures retain both
supplemental results. OBS was unavailable.
[Fixture and controls](rdp.md#opaque-triangle-opcodes-and-foreground-z)

ROM SHA-256
`91d513addbc3e418948972ce061188d137bfbdcd83be0115d352f301d04c4f3f`.
The loadable segments match fixture revision `c302261`
apart from the captured build label `6b0740e`.

All seven arms used the exact opaque mode `EF882C3F 00552078`
and the 11,312-byte range `270000..272C30`. Texture upload and
plane initialization completed before the timed END offer.
All three passing arms drew both color witnesses, wrote the
same Z values and matched the full color/depth hashes
`438D4965` and `16F0EEC5`. All three rejection arms
retained the clear color and the foreground Z plane. The NOP
control retained clear color and the far Z plane. Every arm
retained both guards and cleared raw DP on ACK.

| Arm | END to terminal CURRENT (Count) | END to raw MI.DP (Count) | Terminal CURRENT to raw MI.DP (Count) |
| --- | ---: | ---: | ---: |
| 0F shade pass | +236,198 to +236,507 | +243,688 to +244,019 | +7,430 to +7,560 |
| 0D shade pass | +239,939 to +240,260 | +243,754 to +244,007 | +3,724 to +3,838 |
| 0F textured pass | +236,178 to +236,543 | +243,669 to +244,026 | +7,414 to +7,559 |
| 0F shade reject | +130,364 to +130,622 | +134,526 to +134,760 | +4,069 to +4,201 |
| 0D shade reject | +132,348 to +132,649 | +134,453 to +134,731 | +2,044 to +2,158 |
| 0F textured reject | +130,391 to +130,662 | +134,545 to +134,784 | +4,069 to +4,186 |
| padded NOP | +2,870 to +3,003 | +2,909 to +3,046 | −28 to +90 |

The signed contrasts below pair trials from the same
reciprocal pass. The 0D intervals include the eight NOP
qwords in each equal-length slot.

| Contrast | END to terminal CURRENT (Count) | END to raw MI.DP (Count) | Terminal CURRENT to raw MI.DP (Count) |
| --- | ---: | ---: | ---: |
| 0D minus 0F shade, pass | +3,482 to +3,984 | −228 to +256 | −3,834 to −3,620 |
| 0D minus 0F shade, reject | +1,763 to +2,192 | −283 to +130 | −2,142 to −1,942 |
| Reject minus pass, 0F shade | −106,096 to −105,615 | −109,437 to −108,982 | −3,473 to −3,247 |
| Reject minus pass, 0D shade | −107,875 to −107,304 | −109,532 to −109,025 | −1,767 to −1,566 |
| Reject minus pass, 0F textured | −106,140 to −105,551 | −109,461 to −108,920 | −3,458 to −3,259 |

Padded 0D reached terminal CURRENT later in both depth
conditions and had a shorter tail. Raw DP intervals
overlapped for the two opcodes within each depth condition.
The constant-texture 0F contrasts also overlapped zero. An
entirely rejected 0D batch still took about 135,000 Count
to raw DP, compared with about 3,000 for the NOP list.

The identical ROM matched the surface, transfer and IRQ
checks on selected Mupen v27 and ares v20. Their timing
kept passing and rejecting 0D at nearly the same raw DP
time. The ares host relink reads the guest trace using
sealed machine objects.

| Build | 0D passing raw DP (Count) | 0D rejecting raw DP (Count) | Reject minus pass (Count) |
| --- | ---: | ---: | ---: |
| N64 | +243,754 to +244,007 | +134,453 to +134,731 | −109,532 to −109,025 |
| Mupen v27 | +2,816 to +2,883 | +2,816 to +2,879 | −67 to +63 |
| ares v20 | +210,727 to +210,811 | +210,723 to +210,815 | −85 to +88 |

Both reference runs used lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The motivating Y79 shade-work report SHA-256 is
`f65f074017c2ea9fd6d9ed87d81c7f88aa3438d372e6f384cb114f1c57c9dcb5`.
The signed Accu64 timings apply to the authored geometry,
command layout and depth planes.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `00a26d4470b5f011650903bc96c725a5ef9ceda87dcf3af54ca8c270f13825ea` |
| N64 supplemental boot B USB | `52388055441569178c7f5f1cfb4a8900938e97119dd85683be565633c2444315` |
| N64 supplemental boot C USB | `c585585c2ebbb6d1475ea00d8b3cf78b8d66027f063dd243f37eff6640de870d` |
| N64 boot D USB | `8deb8671e8c1c97dd4bc779a160ad0ac433710a1fc5349a8846a0349a57ad0fa` |
| Selected Mupen trace | `e70d35c04fe6255e2d39f7d456e5cda3f5ec9daef0402c1d1f5194453f7a64c3` |
| Selected ares trace | `8b3ae7bead83a7fd0e82ebf46cd7ca01114a2464aefa3921c1979b009685bfe5` |

The exact ROM and ELF, raw USB and passive emulator packets,
signed ranges and verifier are archived under the ROM SHA-256.

## Sustained wrapping DMEM DMA under CPU and VI load

ROM `04eb4b5ad40e3db181d4ad75120286a98b5babba64365fe94247231c7d7596eb`
passed all 16 arms on each of two direct SummerCart64 NTSC cold
boots with Expansion Pak and four neutral ports, after 5.021
and 5.030 seconds off. The test starts with AI idle and an
acknowledged prior FullSync. Each arm checks unchanged DPC CURRENT
and END, clear raw MI.DP, the full DMEM payload, and raw MI.SP and ACK.

| CPU and VI arm | Common live rate, bytes per Count | Late live rate, bytes per Count |
| --- | ---: | ---: |
| Cached, blank | 8.407–8.523 | |
| Uncached, blank | 6.024–6.104 | |
| Cached, visible | 7.097–7.184 | |
| Uncached, visible | 4.950–5.025 | 3.111–3.159 |

The combined arm's late snapshots bracket +155,664…+156,045
and +243,723…+244,058 Count, at beams 296 and 354. It completes
2,600–2,609 CPU loads across that window and shows
993,448–995,112 payload bytes at the later cut. The first
observed drain follows within the aggregate bracket
+243,723…+256,752. The other three arms are drained at
the later cut. This synthetic workload has its own measured
rate, independent of the game's CPU and RCP activity.

Both selected engines pass the functional checks and are
already drained at the late cut, **+53,464…+55,128 payload
bytes** relative to the console. Ares's common combined-arm
rate is +0.204…+0.338 bytes per Count above silicon. Its drain
bracket overlaps the hardware interval. Mupen is drained by
its first cut, bounding its drain residual to
−256,752…−210,725 Count. The missing live interval remains
explicit.

The exact detached components from the game comparison
run the authored ROM at 8.460–8.537 bytes per Count in the
common combined-arm window, **+3.435…+3.587** above N64.
Their terminal cursor is visible by the +155,648 cut, with
an observed drain residual of −150,248…−87,846 Count.
The build on the newer selected Mupen base reproduces the
same raw packet. These comparisons do not select either
trial in the reference lock.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `71d3252b46ee24ad8f0c789ddb914cad64c888e6815828071c0f62dd3819687f` |
| N64 B | `306c2271ce61adebd6f0fdc1702dcf24b6620450fe2fa3ae0a858292fd8b8d09` |
| Selected ares | `d3542657ca8417e47ba62ebcc43a7f4d7324cf80ae52cb0823d76b80455b3009` |
| Selected Mupen64Plus | `7156d6af71005cfcb54409f028886e652848680b2d4b289c619837eb23f3a884` |
| Detached Mupen64Plus | `dede8ead5ecb073fb98db49279c7904d97b1bd57a2cf47b28ed7685f03ef4360` |

The full original-console comparison matches all 873 outcomes
on main `b211f28` and candidate `7e1a0a5`. Both new probes are
standalone. The validation archives indexed by ROM SHA-256
retain exact wires, comparisons and native component pins under
selected lock `2f1c1470…` and the detached game lock `39496a0d…`.
[Fixture and decoder](rsp.md#sustained-wrapping-dmem-dma-under-cpu-and-vi-load)


## Sustained DMEM DMA CPU ring placement

ROM `f5f542ebc6f04e9c2688b528ef18586829268b3edd696a13a2535eab431f9386`
passed 32 arms on each of two direct SummerCart64 NTSC cold
boots with Expansion Pak and four neutral controllers.
All BREAK, MI.SP, ACK, source/DMEM guards and DPC idle
checks passed. Count is relative to the bracketed SP release.
Payload and CPU comparisons are `2B5840` minus `335840`.

| Uncached CPU arm | Source crosses `300000`, high ring | Source crosses `300000`, relocated ring | Payload at the scheduled cut | Completed CPU loads at the cut |
| --- | ---: | ---: | ---: | ---: |
| Blank, +96,000 | 96,006…96,441 | 141,008…145,469 | −196,736…−193,848 bytes | +446…+459 |
| Visible, +123,000 | 119,006…123,499 | 174,006…178,499 | −182,344…−178,136 bytes | +709…+733 |

At +32,768 Count, well before either source crossing,
relocation already reduces uncached progress by 43,480…46,168
bytes blank and 21,296…24,496 visible. Both cached-placement
contrasts include zero at that cut. The early high-ring
uncached rate slows by 0.168…3.769 bytes/Count blank and
0.180…3.237 visible between the two sampled windows.
The rate contrasts around the relocated crossings both
include zero. The measured shift depends on CPU ring
placement. These apertures do not identify the bus grant
mechanism.

Both selected engines pass the functional checks and miss
all four signed relocation comparisons. Ares resolves
only −904…+1,288 bytes blank and −1,032…+1,032 visible at
the scored cuts. Mupen has already drained there and
reports a zero byte contrast. Exact packets retain Count
and beam apertures, raw cursor pairs and signed residuals.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `e7352613b5f88d33a05ae6a710a11b04c5f33d22e44d92a3bffb9a5abf5c98fa` |
| N64 B | `2895d6302af900d7bc1660db378be721dc0a47d5b4a3cbbde4a9edca64337163` |
| ares | `f6685414724ab5140cb15056ee4abee44f07166fa55fdb2d57b8c6d3a1b46099` |
| Mupen64Plus | `b39c263ff130eab6815c606fc594cd54ad279d5e880247acb36907aabb001d07` |

Both ROM-indexed archives retain the raw hardware and
native packets under reference lock `2f1c1470…`.
The full original-console comparison matched all 873 outcomes
on baseline `7bc1118` and candidate `e0e9105`.
The two parent standalone rebuilds differ only in SDK
source-line metadata and retain identical stripped ELFs.
[Fixture and decoder](rsp.md#sustained-dmem-dma-cpu-ring-placement)


## Clean D-cache refills during wrapping DMEM DMA

ROM `cd0e68917e1475ce3d8a5dcc615534c94716629a1bb316667dde9b33c2c3ea8d`
passed all 16 arms on each of three direct SummerCart64 NTSC
cold boots with Expansion Pak and four neutral ports. All eight
paired load bursts per boot had coherent live DMA cursors.
The warm loop took 120–121 Count across all three. The first
common cut was +32,768 Count for the early visits and +122,880
for the late visits. Both arms’ first-cut Count apertures
overlapped in all 24 pairs. The payload contrast subtracts the
cold-minus-warm difference at the initial snapshot.

| Aperture and display | Cold minus warm, CPU Count | Warm-first adjusted bytes | Cold-first adjusted bytes |
| --- | ---: | ---: | ---: |
| Early, blank | +1,700…+1,701 | +768…+4,952 | −5,512…−1,712 |
| Early, visible | +1,732…+1,850 | −8,080…−4,240 | −7,312…−3,720 |
| Late, blank | +1,353…+1,401 | −8,592…−4,872 | −8,336…−4,616 |
| Late, visible | +1,393…+1,432 | −7,696…−4,936 | −7,824…−5,192 |

The early blank signs recur in both reciprocal visits on each
boot. Visit order is an observed association. The fixture
does not isolate its cause. The later blank pairs drained by
the second common cut. The early and late bursts put the SP
cursor in different and same 1 MiB regions relative to the
CPU lines, respectively. Aperture and source region vary
together.

The earlier supplied physical ROM `0fb7419b…` and packet
`caaf3a15…` also verify with the decoder and reproduce both
early blank directions. The timing comparison uses the three
cold packets from the integrated ROM. Both selected engines
pass the functional checks but produce only +1,127…+1,129
CPU Count of paired refill cost. Ares has active bursts and
every adjusted first-cut interval includes zero. Seven of those
eight intervals miss the corresponding physical band. Mupen
has drained before the first aperture, so no live payload pair
is available. The archive retains the exact signed residuals,
raw Count and cursor samples, and reference lock `d371ea65…`.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `498439c03225780ee847c46270d1cf4450fc02815cb507f45d3cd87e70feaffb` |
| N64 B | `8f701fbdc0b047740053ffae990ca0a60ab404835d83d40b4ffa11480c5754be` |
| N64 C | `941e425fa9789bb61bdd8f5d98ca085fa66b4fcb891e4ac53bad8eb5c9eb0386` |
| ares | `8bf6beab40a2b769d0bca3bc6b7fc9e0118ec46dc4e65364b4ff90eb92073c75` |
| Mupen64Plus | `3c030f168a81e5829e77b5a2a0a13acfeb571d2810cf30e884d66ed18522c755` |

[Fixture and decoder](rsp.md#clean-d-cache-refills-during-wrapping-dmem-dma)


## Dirty D-cache victims during wrapping DMEM DMA

ROM `e065df75784933e4bc313ed3b3b71616516bbe13be8ca206b838115f2cc86c27`
passed all 12 arms on each of three direct SummerCart64 NTSC
cold boots with Expansion Pak and four neutral controllers.
Every burst stayed in the CPU buffers' 1 MiB region. The dirty
arms verified 48 resident tags and 48 exact backing updates.
Both common cuts retained a negative initial-adjusted payload
contrast in every reciprocal visit.

| Integrated hardware | Dirty minus clean CPU Count | Clean burst SP bytes per Count | Dirty minus clean SP bytes at +114,688 |
| --- | ---: | ---: | ---: |
| H_START zero | +1,255…+1,369 | 4.199…4.345 | −7,960…−2,168 |
| Visible | +1,243…+1,375 | 3.057…3.157 | −6,984…−2,112 |

The rates use each arm's own burst aperture. They remain
observations because dirty changes the CPU burst duration.
The signed payload compares both schedules at the same
nominal deadline, subtracting their baseline payload
difference and retaining the intersecting Count brackets.
The physical result measures this exact contention workload.

The original `0d247605…` ROM and `8b375430…` packet
reverify independently. All exact native runs on the integrated
ROM pass the resident, backing and terminal functional checks.
Selected ares measures 7.207…7.462 bytes/Count in visible
clean bursts, with all four first-cut contrasts including zero.
Selected Mupen is drained before the burst and has no
simultaneous payload measurement. The checker keeps this
absence separate from a resolved signed difference.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `e01f2fdbce65debe5945c3909c428aadc48724523d73436e354429dd6b1235bb` |
| N64 B | `5cdb374898be8ea59ffeea3a9d29712b9065f06051d6f1a8003fb2daf2828504` |
| N64 C | `4658138ab91ae95654b3b30a0eff88b7e881c12f08ce9bd504f0bfdd4910dc9c` |
| ares | `366a788641cdf9845fafeb97095b00da31734a99d8282782f705a9b5200b2c79` |
| Mupen64Plus | `2fddb2dbc4e313c0ecc0ab08f9eb88f78e8b3a98089341d879c6c7a034db003b` |

The ROM-indexed archive retains the raw frames and native
component identities under reference lock `f48b11ac…`.
[Fixture and decoder](rsp.md#dirty-d-cache-victims-during-wrapping-dmem-dma)


## Phase-matched maximal DMEM DMA and RDRAM placement

The scored ROM passed 96 #1035 trials across three cold
NTSC N64 boots and their targeted reruns. All three boots
also passed 12 #1036 trials each. All runs used an EverDrive-64
X7 volatile USB upload, Expansion Pak and four neutral
controllers. Boots A and C matched all 711 prior outcomes.
Each 712-row batch had 277 exact matches, 265 observations,
145 timings in range, an expected BREAK, the known X7 #139
difference and 23 planned skips. Supplemental boot B
returned `0x22` on #529 before either DMA case ran. Boot C's
targeted #529 rerun recorded all four read intervals. OBS
was unavailable. The qualification uses the USB captures.
[Fixtures and controls](rsp.md#maximal-dmem-dma-under-concurrent-cpu-dp-and-vi-work)

The scored ROM SHA-256 is
`3e453edd5954fc241f05353b15e4bcca439a9d5ac3c434c5c306ad96bce4bff0`.
Its loaded guest matches the fixture revision `448d3ba`
apart from the captured build label `1cdd20e`. The separate
primary-only ROM `558d7a6df0569f52e2f4cff4da4352922838c79d277f9c2af6c9d998d16c0621`
also passed its cold #1035 batch and targeted rerun.

At the +49,152 Count checkpoint, all 144 reported pairs on the
scored N64 ROM had valid cursors, launch halfline 192 and
checkpoint halfline 224. Each pair held the other two arm bits
fixed. These are conservative active-minus-control byte
intervals over both reciprocal orders and all three boots.

| #1035 contender | N64 cold `3BA000` | N64 rerun `40E000` | ares v20 cold |
| --- | ---: | ---: | ---: |
| Uncached minus cached CPU | −180,320 to −175,448 | −99,136 to −89,256 | −103,232 to −94,776 |
| Visible minus blank VI | −63,488 to −59,120 | −63,360 to −53,864 | +23,208 to +31,360 |
| Outstanding minus drained DP | −1,536 to +2,952 | −1,152 to +2,824 | −1,096 to +896 |

The lower-source CPU score accepts −215,000 to −155,000
bytes from `3A0000` through `3C0000`. The upper-source CPU
score accepts −112,000 to −83,000 for starts at or above
4 MiB. Other lower allocations use −215,000 to −83,000.
The VI score accepts −71,000 to −48,500 bytes. These ranges
include the published `3AC000` cold source, the current
cold source, and the calibrated upper-source reruns. They
allow cursor and Count variation. DP cursor effects remain
observations and the original delivery and terminal checks
are scored separately.

On the identical scored ROM, ares returned `00000180`, the
CPU and VI contrast bits. Its original progression, DP and
terminal checks passed. The published v20 receipt
`a67149f26cba67a477403ac03283b6d27b7d8c06f320ffc298769f76e2695a88` had the same reversed
VI effect on the earlier ROM. Mupen v27 returned `00000006`
for the missing active progress and early DP. Both used
reference lock `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The passive ares host reader used the sealed machine objects.

### Fixed-address 4 MiB sweep

#1036 drained and acknowledged the RDP list before release,
kept the VI horizontal window zero and swept the three
SP addresses with both uncached CPU sources `335840` and
`535840` on each cold boot. The early checkpoints verified
each placement relative to 4 MiB. All final cursors and
LEN aliases matched and all 1,024 words per final DMEM
row passed. The timing entries are upper-minus-lower CPU
placement at the same SP address, in signed payload bytes.

| SP layout | N64 +12,288 Count | N64 +49,152 Count | ares +12,288 Count |
| --- | ---: | ---: | ---: |
| Below `3C0000` | +27,064 to +29,496 | +70,888 to +74,640 | −1,024 to +640 |
| Crossing `3F0000` | +16,544 to +18,720 | +16,288 to +18,792 | −640 to +896 |
| Above `404000` | −896 to +896 | −1,280 to +1,664 | −512 to +640 |

Moving the CPU buffer speeds SP progress when the source
starts below or crosses 4 MiB. Above 4 MiB the paired ranges
overlap zero. This places the asymmetric effect within a
single boot, with the same CPU code and SP descriptor.
Ares passed #1036's functional checks and its timing
intervals overlapped zero in all three layouts. Mupen
returned `00000404` for the early cursor observations.
The source placements, signed Count brackets, CPU loads,
DP state and terminal data remain in the exact captures.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 primary-only calibration USB | `517964b5e452bd5fa93f8cdacb76d2168840436905f37ace4a15d199c9c0518f` |
| N64 scored boot A USB | `3476190c0b3cea22ffb924134d51e48934a4ee545fdfa587b3e81c937663841c` |
| N64 supplemental boot B USB | `33df97376d4ddafa69a035a31362077665898aa00bfd77106ef14aafd02008ed` |
| N64 scored boot C USB | `9413f1a4cece472e689dfda6c36694a1c9a71797247b3a60aa2e74647349f6f6` |
| Selected ares #1035 trace | `d04c36dcff9654cb6e714110477259e84cece6d8fff3df664652ccb44465b6f9` |
| Selected ares #1036 trace | `e29ec1e15ba8a80d45eb952f334184ad1c9154d72cfa96b35460f6b74ee35ba3` |
| Selected Mupen #1035 trace | `22397c559ea7311592ec55ddb9d2bea40c71e9e10c55e1b2c6d79f6574110f9e` |
| Selected Mupen #1036 trace | `93a5e1f8d29fb333d674b118eafd2ef09cdd734830e648bd3f35680ce628b5ce` |

The ROMs, ELF images, raw USB, passive native exports and
verification tools are archived under the scored ROM SHA-256.

### Matched 2, 4 and 6 MiB DMA crossings

The boundary probe repeats the #1036 workload at 2, 4 and 6 MiB
on the same NTSC N64 with an Expansion Pak. It translates both CPU
buffers and the SP source by multiples of 2 MiB. For each boundary
the SP starts at −256 KiB, −64 KiB or +16 KiB. The CPU buffers keep
their offsets within the adjacent 2 MiB regions. All arms use uncached
CPU reads, a zero VI horizontal window, a drained and acknowledged
RDP list and release at half-line 192. The run reverses arm order
on alternating repetitions.

The two initial checkpoints were +4,096 and +12,288 Count. The
crossing arm was below the boundary at the first checkpoint and
above it at the second, with the DMA still active in both CPU
placements. The second cold boot and its USB rerun also sampled the
256-row crossing at +24,576 and +49,152 Count. Across the two cold
boots and two targeted reruns, all 256 pairs matched the functional
checks. Both ROMs also matched the original #1036 test.

The table reports extra SP payload bytes with the CPU buffer in the
higher region. Every matched comparison of the 2 or 6 MiB result
against 4 MiB bracketed zero, including the later checkpoints.

| Boundary | Below, +12,288 Count | Across, +12,288 Count | Above, +12,288 Count | Across, +49,152 Count |
| --- | ---: | ---: | ---: | ---: |
| 2 MiB | +25,776 to +28,856 | +15,904 to +18,208 | −1,152 to +1,280 | +16,160 to +18,472 |
| 4 MiB | +26,416 to +29,240 | +15,392 to +18,208 | −1,280 to +1,536 | +15,136 to +18,336 |
| 6 MiB | +26,544 to +29,880 | +15,776 to +19,104 | −1,792 to +1,152 | +15,392 to +18,848 |

The below and above arms use 32 rows. The entries for the crossing
use 256 rows. Both 24- and 32-row descriptors reproduced the early
256-row result. The 4 MiB tagged holdout filled the DMA rows of a
24-row descriptor from `0x3F0000` to terminal cursor `0x41EF48`.
Its source fits in a 192 KiB page-rounded reservation, including
64 KiB of base RDRAM. The two CPU read buffers use the existing
fixed addresses `0x335840` and `0x535840`. The tagged arm measured
+15,520 to +18,720 bytes at +12,288 Count.

These comparisons use incoming DMEM DMA. The early and long-window
probe ROM SHA-256 hashes are
`f14ea27008c4a6cca65239dfb86ee5a59c3a9bab0fd98cd6a1d54a0deb2b8fca`
and `5cbb805591a3309217cef2f632c7eac2a84c7fd1db3046b2ccdea695de6cd5fa`.
The ROMs, input snapshots, raw USB and replay scripts are archived
under the long-window ROM hash.

## Compare-only Z blending and RDP fetch backpressure

ID 1140 passed all 32 scored trials on two independent cold
NTSC N64 boots and their targeted reruns. The earlier cold
calibration and its rerun measured 16 trials before scoring.
Every boot used the EverDrive-64 X7, Expansion Pak and four
neutral controllers. The two scored 711-row batches had 276
exact matches, 265 observations, 145 timings in range, one
expected BREAK, the known X7 #139 difference and 23 planned
skips. All 710 earlier outcomes agreed with the preceding
main qualification.
Both scored boots were verified over USB. OBS was unavailable
for optical capture of the final ROM.
[Fixture](rdp.md#compare-only-z-blending-and-rdp-fetch-backpressure)

The scored ROM SHA-256 is
`263c9aa9ebcffd46d8fe5aa71b21e1dd4efe22ab9ed62953e6e171796adc5713`.
Its loadable segments match the final build apart from the
captured revision label `af40ad8`.
The calibration ROM is
`c2067264eef75ba76000b0df82eb6eb2751954b12a367989c32a035c24f4c85a`.

The earlier combined ROM `369d5f4dc43de8980c19421e1bae2e5da7d9daa383d516818dac9d30bc1bef81`
passed #1140 on both boots and their targeted reruns. Both
cold batches exposed one #797 finite hot arm with zero
FCSR and product words and a matching output hash
`985944E5`. In that ELF the witness linked at `80087220`
and written through KSEG1 shares a D-cache line with cached AI
bookkeeping at `80087228`. A dirty eviction can restore stale
data over the uncached witness. The scored build gives the witness
its own aligned 16-byte line. Both native runs also
returned `0x8` before the repair. The isolated witness
restored their known #797 timing-only results `0x3F00`
(Mupen) and `0x3E00` (ares). The archive retains both
ELF layouts and the earlier USB and emulator traces.

By the +512 target, all triangle arms held CURRENT at
START plus 480 with 3,824 bytes unread. The +1,024 and +2,048
samples retained that cursor, STATUS `160` or `168` and
raw MI.DP clear. Their actual brackets spanned +1,031 to
+1,099 and +2,058 to +2,120 Count from the launch epoch.
The padded NOP arm had reached END and raised raw MI.DP
at the +2,048 target. Both
covered arms painted the two sampled words `07C107C1`. The
zero-area and NOP arms retained `22232223`. The two covered
modes had distinct, repeatable color hashes. All arms kept
the clear depth image and both guards, and cleared raw DP
on acknowledgement.

The two independent completion brackets and the interval
between them are in Count. The ranges cover both scored
boots and their targeted reruns.

| Arm | END to terminal CURRENT | END to raw MI.DP | Terminal CURRENT to raw MI.DP |
| --- | ---: | ---: | ---: |
| Blend and image-read | +278,248 to +278,634 | +303,318 to +303,681 | +24,980 to +25,123 |
| Bits clear | +207,929 to +208,111 | +226,551 to +226,708 | +18,529 to +18,704 |
| Zero area | +55,671 to +55,801 | +60,612 to +60,698 | +4,864 to +4,979 |
| Padded NOP | +1,132 to +1,334 | +1,197 to +1,377 | +4 to +90 |

Paired blend-and-image-read minus bits-clear contrasts
are calculated within each reciprocal pass.

| Build | END to terminal CURRENT | END to raw MI.DP | Terminal CURRENT to raw MI.DP |
| --- | ---: | ---: | ---: |
| N64 | +70,215 to +70,705 | +76,675 to +77,130 | +6,291 to +6,564 |
| Mupen v27 | −23 to +63 | −19 to +59 | −24 to +24 |
| ares v20 | +85,325 to +85,479 | +93,121 to +93,243 | +7,702 to +7,859 |

On the identical ROM, selected Mupen returned `80888888`.
It passed the render witnesses and missed the sampled fetch
plateau in all three triangle arms. Selected ares returned
`80880080`. It matched the plateau in the two covered arms
and the bits-clear timing. Its zero-area raw DP arrived at
+24,501 to +24,555 Count
with all surface witnesses intact. The ares host relink
reads the guest trace using sealed machine objects. Both
runs used reference lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.

The motivating Y79 census is indexed by SHA-256
`741b13b30b95f35e556996c0078accd3c1b69a677d907214df2378f2f58fe2e8`.
This independently authored batch measures service in the
specified pixel mode and geometry with scanout stopped.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration USB | `61f9fbe4508f2a984ac0ba1c5545e354541e1154ca5919110d8918b81471d46d` |
| Scored boot A USB | `74687addccf398c1d32bdc5e176a91830aa47fd3e86daf4c9cf3f8d9913210d7` |
| Scored boot B USB | `b330e7754103ac78e845ceccebdc67b910b557be28dd1eab1f79992fc933c572` |
| Selected Mupen scored trace | `63a0f6ed01904cf1582fc4f7a8c336e3582733547113a30984858893372f14de` |
| Selected ares scored trace | `2c3d8659263bfc769792a77a52c0dc17dad2398ed57d12b0628c3bdc0735de77` |

The exact ROMs and ELFs, raw USB and optical captures,
signed ranges and native traces are archived under the
scored ROM SHA-256.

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
[Fixture](cpu.md#cop1-conversion-exceptions) · [Result format](results.md#text)

## Partial triangle across disjoint RDP ranges

ID 1139 passed 40 scored trials across two independent cold
NTSC N64 boots and a targeted rerun on each boot. An earlier
cold calibration and rerun passed all five arms in both orders.
All runs used the EverDrive-64 X7, Expansion Pak and four
neutral controllers. Both scored 707-row batches had 272 exact
matches, 265 observations, 145 timings in range, one expected
BREAK, the known X7 #139 difference and 23 planned skips. All
706 prior outcomes matched the preceding qualification.
[Fixture](rdp.md#partial-triangle-across-disjoint-rdp-ranges)

The scored ROM SHA-256 is
`c53e0756c6b8722eb0c4982e61063a8c37bd848bf0fac0c6dbbe406d474a36b2`.
Its loadable segments match fixture revision `372eb77` apart
from the build label `f6d55e3`. Boot A supplied the corrected
summary, results and timing screenshots. All three optical
packets matched their USB generations.

In the split arms the old prefix stopped at CURRENT and END
`263020` with STATUS `0E8`, both pixels grey and raw MI.DP
clear. A disjoint START latched with STATUS `4E8` while END
and CURRENT stayed at `263020`. All four draw arms reached
their new END, raised raw MI.DP, and returned `F801` for the
first and last covered rows. ACK cleared MI.DP. The empty
range accepted CURRENT `263E00` with STATUS `0A8` and
stayed grey with raw MI.DP clear through the 1,024 Count
hold. Extending END to `263E08` raised a fresh DP without
changing the pixels. The `716D` guard survived every arm.

These signed intervals combine both cold boots and their
targeted reruns. They bound the differences from the final
END write to fetch completion and raw IRQ, using the polling
brackets and the early post-END snapshot. Overlapping
brackets can give a small negative lower bound.

| Arm | Terminal CURRENT | END to CURRENT (Count) | END to raw MI.DP (Count) |
| --- | --- | ---: | ---: |
| Lower START | `262058` | −3 to +223 | +27 to +258 |
| Upper START | `263858` | −3 to +129 | +214 to +254 |
| Contiguous END only | `263078` | −3 to +153 | +215 to +256 |
| Bulk | `263078` | +4 to +153 | +245 to +301 |
| Empty, then FullSync | `263E08` | −3 to +129 | −2 to +166 |

Selected Mupen v27 passed the cursor, pixel, guard and IRQ
checks on the identical ROM. It already had both red pixels
and raw MI.DP set in every disjoint post-END snapshot. The
N64's corresponding samples kept raw MI.DP clear. The upper
START raw IRQ interval was −2 to +24 Count in Mupen.
Selected ares v20 also passed the functional checks. Its
upper START raw IRQ interval was +310 to +342 Count. Its
host relink reads the final guest packet using sealed
machine objects. Timing and early STATUS are recorded
separately from the score. The reference lock SHA-256 is
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.

The calibration ROM is
`7cd1c45be81f383ee438fa8a6c0e8fb7abbcea436a7ad4c3848b81aa4ef98f79`.
The motivating native-only retained-renderer comparison used
another authored ROM and is indexed by receipt SHA-256
`6596a98a24b16373e858a3b079b15449ee70a54ad5dab005295433d3b4585804`.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration USB | `8e135c05fa79f22ff144ffc788d99389020735d7e49667ea7f497528c1298fca` |
| Scored boot A USB | `f1aa0822610efe64eb2a1d0b5050a4b5e32956651bf7c880412ba377acb38449` |
| Scored boot B USB | `598947a1f5bca8bb36534583b3669c3a6788fc991e4a9481d96a346629eca4fb` |
| Selected Mupen scored trace | `cc8121ebff1b71c3fe1aa7d9fd499cd682e9268746b4995c615c5897c5c97ca1` |
| Selected ares scored trace | `776edc4f0ef4fab55927266db9b7c50b44813eedf926cc7adbf375290b738dff` |

The exact ROMs and ELFs, raw USB and corrected optical
captures, signed timing ranges and verifier are archived
under the scored ROM SHA-256.

## Triangle color visibility before FullSync

ID 1138 passed all 448 trials on two independent cold NTSC N64
boots and their targeted reruns. An earlier cold calibration
boot and rerun established the read windows before scoring.
All jobs used the EverDrive-64 X7, Expansion Pak and four
neutral controllers. The scored 706-row batches recorded 271
exact matches, 265 observations, 145 timings in range, one
expected BREAK, the known X7 #139 difference and 23 planned
skips. All 705 earlier outcomes matched the preceding suite.

The scored ROM SHA-256 is
`7fd1c380854acab8603fe3afc19b9ee922ec91f826d13f547128c94662ad1e0c`.
Its loadable segments match fixture revision `ea9ada6` and
the landed build apart from the base build label `0ba74dc`.
Scored boot A supplied the refreshed runbook screenshots, with
all three optical packets verified against the USB results.
[Fixture](rdp.md#triangle-color-visibility-before-fullsync)

Each trial samples a single uncached halfword before the only
timed FullSync. Read bounds below are relative to the actual
first END write. The same last-grey and first-red targets held
across the trailing PipeSync and NOP arms and across the early
and deferred successor arms. The ranges enclose individual
read brackets from independent trials.

| Covered row | Last grey target | Last grey read (Count) | First red target | First red read (Count) |
| --- | ---: | ---: | ---: | ---: |
| First | +64 | +56 to +126 | +128 | +119 to +176 |
| Last | +192 | +185 to +241 | +272 | +263 to +331 |

The +192 last-row reads were grey with CURRENT at END and raw
MI.DP clear in the following device snapshot. The +272 last-row
reads were red with the same cursor and IRQ state. The full
trace retains the Count brackets and DPC status for both. The
no-draw controls stayed grey. CPU read brackets were 19–64
Count for draw and 23–70 for no-draw. At the matched targets
the draw-minus-no-draw read-width difference spanned −37 to
+39 Count. The two calibration runs' initial no-draw probes
reached their read targets late while preserving the offer
order. The scored case checks the actual read ordering and
uses the recorded bounds for the publication checks.

Every final FullSync left the two drawn old rows at `F801`,
the successor at `003F` and the same-page guard at `716D`.
The no-draw output stayed `2223`. Each trial also verified
terminal CURRENT and cleared raw DP on ACK.

On the identical scored ROM, sealed ares v20 returned
`00000100` for late publication. Both sampled rows remained
grey at the +1,024 target with CURRENT at END, STATUS `0A8`
and raw MI.DP clear. Sealed Mupen v27 returned `00000080`
for early publication, with red in both rows at the +64
target. Both engines passed the final color, guard and ACK
checks. These runs used reference lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The ares host relink adds the passive result reader with
sealed machine objects. The motivating host-publication
receipt SHA-256 is
`3ca90f64fa13560340b7bf423088ea13be7d4aec10aad6e6683df039348dad06`.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration boot USB | `3fdda8c45e1daa32e534a142838e25013ed89c2b369658ada496cf728e685a6b` |
| Scored boot A USB | `97c8854f60df12cbb3ea1b3fe079828df47078a2a4f3fc329c7d02f66b4d9ccc` |
| Scored boot B USB | `9e31b5354a309dff48751d6ad8f074195e706d35805a4654de28aec7c1864be0` |
| Selected ares scored trace | `6941abdf313ff888bdc214615aab2a4fccc94efedfe73eca5823126f6792ed96` |
| Selected Mupen scored trace | `f4b7bed511d9fe6a48e52c711b24ffdaa352ef73719253d59ac0c0144868a7ba` |

The calibration ROM is
`cedd3edcda26e475d352bc0b7d739f9ce3633b265b8fa02e142063499eaf9aa6`.
The ROMs and ELFs, USB and optical packets, passive emulator
captures and verifier are archived under the scored ROM SHA-256.

## Leading PipeSync and the first END extension

ID 1137 first ran as an unscored calibration on one cold NTSC N64
boot and a targeted rerun. Both arms reproduced the first-extension
pair in all 12 trials. The scored ROM then passed 24 trials on two
independent cold boots and their targeted reruns. These runs used
the EverDrive-64 X7, Expansion Pak and four neutral controllers.
The 705-row batches recorded 270 exact matches, 265 observations,
145 timings in range, one expected BREAK, the known X7 #139
difference and 23 planned skips. All 704 earlier outcomes held,
including #1135 and #1136.

The tested scored ROM SHA-256 is
`3f6f0b85269a5dabe75f89ef346213f4622390a8757d1232e3afa5e6cd1f30ce`.
Its loadable segments match fixture revision `46fca97` and the
landed build apart from the base build label `6620817`. Scored
boot A supplied the refreshed summary, results and #24 detail
images, with all three optical packets verified against USB.
[Fixture](rdp.md#leading-pipesync-at-the-first-end-extension)

All cases use #1135's five-qword prologue at `270000`, the
first work group through `270310` and a single FullSync
successor ending at `270318`. Both arms share the first two
offers, before their sham or FREEZE status write. The brackets
contain sequential END, CURRENT, STATUS and MI reads.

| Observation | Scored N64 CURRENT / STATUS | Sealed ares v20 CURRENT / STATUS |
| --- | --- | --- |
| First prologue read | `270000/1A8` or `270028/0E8` | `270028/0A8` |
| Before the first extension | `270028/0A8` | `270028/0A8` |
| First extension to END `270310` | `270078/1E8` | `270118/168` |
| After the sham successor offer | `270310/060`, `270310/068` or `270318/060` | `270310/1E8` |
| After the frozen successor offer | `2702A8/162` | `270310/1EA` |
| Held FREEZE sample | `2702A8/162` | `270310/1EA` |
| First read after thaw | `2702A8/160` | `270310/1E8` |
| Terminal | `270318/080` | `270318/080` |

The first-extension END write fell within +8,195–8,201 Count
from the post-START epoch on both. The following snapshot fell
within +4 to +50 Count from the write on hardware and +4 to +52
on ares. The physical pair
advances ten qwords with READY set. Ares advances thirty with
READY clear. The opening prologue is retained as an observation
because the initial hardware cursor varies.

The matched successors both report CMD_BUSY at their first
post-offer reads, at +16,395–16,442 Count from the post-START
epoch on hardware. At +24,581–24,624 Count, sham has drained
and raw MI.DP is set. The frozen arm retains its successor
cursor and raw MI.DP is clear. Thaw lets the frozen arm complete.
The guest acknowledges FullSync in both arms. The upper color/depth words `07C107C1` and
`1E801E80`, untouched lower footprint, surface hashes and both
trailing guards agree across all calibration and scored trials.

The same scored ROM on sealed ares v20 returned `00008080`.
Only the first-extension gate failed in both arms. The
successor state gate and render witnesses passed, and #1135
and #1136 still matched. The host-only relink retains the
sealed machine objects under reference lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
The motivating timed-PipeSync trial receipt SHA-256 is
`c640e4a68b1ce0ba7e21b6d6dcade7fa757b04da5c869491e2b0305afde89d16`.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration boot USB | `f029a26d202897f78c2d3bd13560e7608326429acbeae74f53a7a055b74d5149` |
| Scored boot A USB | `2c9f1d24149203c3f6978c499729e78ff42d1c3350e509f50c79f2395a126546` |
| Scored boot B USB | `129551176f2532b55d7db4f320e5f7e73bbbb28e974f7bc29ac98a6c7c179d3f` |
| Selected ares scored trace | `61cf9c88bfa2b62b3438fc5f49d3d100b604be315d5f78299aa135c7bcd9c789` |

The calibration ROM is
`625921c2696d8db5e26c336685fc928ae08428b250ce0b254ee90f123746233d`.
Both ROMs, the calibration source diff, all USB and optical data,
the native captures and the joint-state verifier are archived
under the scored ROM SHA-256.

## RDP draw-side texture use at fixed END offsets

ID 1136 matched across two independent NTSC N64 cold boots and their
targeted reruns, using the EverDrive-64 X7, Expansion Pak and four
neutral controllers. Both boots followed the completed thermometer
lease. The batches each had 704 rows, with 269 exact matches, 265
observations, 145 timings in range, one expected BREAK, the known
X7 #139 difference and 23 planned skips. All 703 existing outcomes
matched the previous qualification, including the #1135 backlog gate.

ROM SHA-256
`6d3cf437683d83abf0afb4d9a32b2329ff1c190f1271e900fdf84438c06d8d30`.
The captured ROM has the base build label `3459a60`. Its loadable
segments match the fixture at `f4c4d2d` and the landed build apart
from that label. Boot A supplied the refreshed summary, results and
#24 detail images. All three optical packets matched the USB results.
[Fixture](rdp.md#draw-side-texture-use-at-fixed-end-offsets)

All 48 measured trials reached END and a raw DP interrupt, cleared
the interrupt on ACK and retained the guards. The two interior colors
were `07C107C1` and `F801F801`, with depth `10801080` in both
footprints. Full color and depth hashes were `438D4965` and
`16F0EEC5` for every arm. Every draw arm used the same 11,952-byte
list span, paced END offsets, geometry and descending Z. The paced
FullSync offer was scheduled for +139,264 Count.

| Schedule | Draw mode | Final END to CURRENT at END (Count) | Final END to raw DP (Count) |
| --- | --- | ---: | ---: |
| Paced | 0F TEXEL0 × SHADE | 106,482–106,667 | 113,958–114,121 |
| Paced | 0F SHADE | 106,486–106,784 | 114,021–114,297 |
| Paced | Padded 0D SHADE | 110,147–110,364 | 113,920–114,141 |
| Bulk | 0F TEXEL0 × SHADE | 238,673–239,012 | 246,148–246,474 |
| Bulk | 0F SHADE | 238,808–238,976 | 246,285–246,468 |
| Bulk | Padded 0D SHADE | 242,475–242,692 | 246,255–246,455 |

These signed intervals pair each arm with the TEXEL0 × SHADE arm
in the same schedule and pass.

| Schedule | SHADE variant | CURRENT-at-END difference (Count) | Raw-DP difference (Count) |
| --- | --- | ---: | ---: |
| Paced | 0F | −167 to +216 | −100 to +241 |
| Paced | Padded 0D | +3,527 to +3,768 | −167 to +47 |
| Bulk | 0F | −120 to +186 | −112 to +163 |
| Bulk | Padded 0D | +3,527 to +3,957 | −167 to +259 |

The two 0F modes overlapped in both timings. Both paced 0F modes
had 5,168 bytes unread at the first final-END sample. Padded 0D
had 5,248 bytes unread there and its CURRENT-to-DP tail shortened
by roughly 3,600–3,800 Count. The signed results include the padded
command layout and observation traffic. The guest scores matched data
and device state, with the timing contrasts retained as observations.

Selected ares v20 and Mupen v27 matched the #1136 data and state
checks on the identical ROM. Ares's 0F combiner contrasts also
overlapped. Its padded 0D moved CURRENT-at-END later by +3,228
to +3,371 Count across the two schedules, with raw-DP differences
of −44 to +50 Count. Across all modes and schedules, ares reached
CURRENT-at-END −34,661 to −32,801 Count relative to silicon and
raw DP −35,158 to −33,662 Count relative to silicon. The host relink
extends only the passive packet reader while retaining the sealed
machine objects. Mupen kept only eight bytes unread at the first
paced final-END sample in each mode and still failed #1135's
separate backlog check. Both captures use reference lock
`8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `cc88b0daf25d82d338b74dd33b5b2d9a45baf00f3ebf3cab4851b06eed9ae1f4` |
| N64 boot B USB | `57da36dd0110082ce3f3bf618e3f6e33fc9af2ba57a6c4b147e83460a7d08f36` |
| Selected ares trace | `7e4f061afa7e228a49bda89c4fb60c973c5a0fbc568c830d362abb797534313e` |
| Selected Mupen trace | `95537b9d39677f0288fc3ac477630993c7dee991cf4ea299a7c50377e35191da` |

The exact ROM and ELF, raw USB and emulator captures, optical data
and signed interval verifier are archived under the tested ROM SHA-256.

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
bound now includes 2,639 Count. [Memory-map observations](memory-map.md#original-console-observations)

## RDP fetch backlog across paced END extensions

ID 1135 passed two independent cold NTSC N64 boots and a targeted
USB rerun on each boot. Both used an Expansion Pak, EverDrive-64 X7
volatile USB upload and four neutral controllers. The 703-row
batches each recorded 268 exact matches, 265 observations, 145
timings in range, one expected BREAK, the known X7 difference at
#139 and 23 planned skips. All 702 earlier outcomes matched the
preceding qualification.

The tested ROM SHA-256 is
`c30d3bb2f8569ce676a5e29fa8aa70b22d8822f54b3129ce3175475a4d39a913`.
The captured ROM carries base revision label `6a93769`.
Its loadable segments match fixture revision `5bbc5fe` and the
landed build apart from that label.
[Fixture](rdp.md#rdp-fetch-backlog-across-paced-end-extensions)

Across eight paced triangle trials, 16 of the 17 pre-extension
samples had unread commands. The first final-END observations had
END `272EB0`, CURRENT `271A80`, STATUS `160` or `168`, and raw
MI.DP clear. The cursor was eight bytes into a 176-byte triangle.
Each trial still had 5,168 bytes unread. The paced NOP trials
caught up before every extension and had no unread bytes in the
first final-END sample.

| Arm | Final END to CURRENT at END (Count) | Final END to raw MI.DP (Count) |
| --- | ---: | ---: |
| Paced triangles | +106,476 to +106,714 | +113,966 to +114,209 |
| Bulk triangles | +238,747 to +238,990 | +246,237 to +246,458 |
| Paced NOPs | −4 to +187 | −4 to +199 |

The paced and NOP final END writes were bracketed at
+139,267–139,273 Count from the post-START epoch. From each arm's
**first** END, raw DP arrived +6,384 to +7,051 Count later in paced
triangles than in the paired bulk trial. From final END, the paced
triangle tail was +113,818 to +114,212 Count longer than paced
NOPs. Negative lower endpoints on an immediate observation reflect
overlap with the write bracket.

All 24 trials passed terminal cursor, interrupt ACK and surface
guards. Both draw schedules yielded color hash `438D4965` and depth
hash `16F0EEC5`, with the green and red interior words and the
expected updated depth in each footprint. The guest scores fetch
backlog and device and rendering controls. Its timing intervals
remain measurements of the authored command stream.

The exact same ROM on selected Mupen v27 scored `00000008`.
Every paced pre-extension sample had already caught up. At the
first final-END sample only the eight-byte FullSync remained.
Paced raw DP was bracketed at −3 to +269 Count from final END,
or −114,212 to −113,697 Count against the N64 interval. The
bulk and NOP controls, draw hashes and guards matched the guest
checks. The core SHA-256 was
`34b5b9c3b96d490bdcfaa7817b87348d9a0e48cb3da2893fe19e8c3d44caa4da`
under lock `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.

Boot A produced complete USB round trips and two decoded optical
frames. Its screenshot reader expected the selected row to be the
first row of the timing page. Boot B used the actual first row
and verified the summary, first result page and #24 timing detail
against the USB generations. The refreshed screenshots are from
boot B. The two console leases were separate and restored the
neutral controller configuration before release.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `fcd38ed9190b11bbeea1eafa0643ab5eb2e5e43a68662004bd71944dd4e63397` |
| N64 boot B USB | `2f48903429835948d35ca592ea8c32bec56d602cd0d77d3e105f5081f30c6e25` |
| Selected Mupen trace | `29579d92883f4216dc2752389956e2fe045d0190fd79a4d53c3bd40473406883` |

The exact ROM, USB and optical data, selected-emulator packet and
decoder are archived under the tested ROM SHA-256.

## Maximal DMEM DMA under concurrent CPU, DP and VI work

ID 1035 passed two cold NTSC N64 boots and a targeted USB rerun
after each boot. The console used an Expansion Pak, an EverDrive-64
X7 volatile USB upload and four neutral controllers. The 702-row
batches each recorded 267 exact matches, 265 observations, 145
timings in range, one expected BREAK, the known X7 difference at
#139 and 23 planned skips. All 701 existing outcomes matched the
preceding qualification. OBS was unavailable and the raw USB
packets were complete.

ROM SHA-256
`b28166270a3a28c508b2c770286316d02fa4d9494283f01c304bb866792b3110`.
Fixture source `129f029`. The loaded guest matches that revision
apart from the build label carried by the captured ROM.
[Fixture and controls](rsp.md#maximal-dmem-dma-under-concurrent-cpu-dp-and-vi-work)

All 64 trials had matching advancing cursors at the first four
checkpoints, no SP FIFO successor, a terminal MEM of zero, terminal
DRAM equal to source plus `1FE808`, both LEN aliases `FF800FF8`
and 1,024 correct final DMEM words. At beam 192 the outstanding arms
had DPC status `60` or `68` and raw MI.DP clear. They were still
command-busy at +110,592 Count. All drew both framebuffer endpoints
and reached DPC END. The first outstanding DP notification was
bracketed by the last sparse checkpoint and the later drain poll
(+270,335 to +544,125 Count across the arms). The drained controls
had already observed and acknowledged the same FullSync at launch.

The DP comparisons below use matched arms. Summary ranges enclose
the measured cursor and Count brackets across the two boots. The
cold batches started at DRAM `3AC000`. Both targeted reruns
allocated the same geometry at `401000`.

| RDRAM placement | CPU reads | VI scanout | +4,096 to +49,152 bytes/Count | +49,152 to +110,592 bytes/Count |
| --- | --- | --- | ---: | ---: |
| Cold batch | Cached | Blank window | 8.315–8.514 | 8.379–8.525 |
| Cold batch | Uncached | Blank window | 4.382–4.513 | 6.349–6.470 |
| Cold batch | Cached | Visible | 7.078–7.268 | 7.138–7.273 |
| Cold batch | Uncached | Visible | 3.250–3.357 | 5.165–5.277 |
| Targeted rerun | Cached | Blank window | 8.317–8.527 | 8.375–8.528 |
| Targeted rerun | Uncached | Blank window | 6.332–6.504 | 6.346–6.471 |
| Targeted rerun | Cached | Visible | 7.071–7.278 | 7.135–7.271 |
| Targeted rerun | Uncached | Visible | 5.245–5.396 | 5.253–5.374 |

With all three contenders active, the cold batches copied
633,936–638,168 bytes at +139,267–139,631 Count and
938,240–941,992 bytes at +196,612–197,063. The rate between those
observations was 5.246–5.369 bytes per Count. The early cold window
in this arm ends just before the DMA crosses 4 MiB. The targeted
reruns start above that boundary.

At the +49,152 checkpoint, signed contender-minus-control intervals
from otherwise matched cold trials were:

| Contender | DMA bytes | Completed CPU loads |
| --- | ---: | ---: |
| Uncached versus cached CPU reads | −199,336 to −188,784 | −6,468 to −6,363 |
| Outstanding versus drained DP | −2,440 to +2,176 | −41 to +97 |
| Visible versus blank VI window | −64,640 to −53,960 | −54 to +89 |

This ROM scored coherent progression, activity, final state and
payload and kept the rates and signed contrasts as observations.
[Later signed scoring and placement controls](#phase-matched-maximal-dmem-dma-and-rdram-placement). The Y79 trace supplied the
long-descriptor and contention question. Its physical receipt
SHA-256 is `12f248842a86cf091930dede6fb55e8aff00a1eb40628387fb8e79d0db2eeb91`.
The Accu64 workload uses authored RSP instructions and synthetic data.

Selected Mupen v27 ran the identical ROM with core
`34b5b9c3b96d490bdcfaa7817b87348d9a0e48cb3da2893fe19e8c3d44caa4da`
under lock `8a70385c82ce767efcf23fbbeb0c489ba28b6224e25add3dea47a4c47533b30d`.
It reached the terminal DMA state before +4,096 Count in all 16
trials. In all eight outstanding-DP arms, DPC was already idle
and raw MI.DP was set before SP release. Final cursors, both LEN
aliases and DMEM payload passed. Its aggregate was `00000006`.

| Capture | Raw SHA-256 |
| --- | --- |
| N64 cold boot A and targeted rerun USB | `120dae1374687491e77cf21bce833ba52ec7afed7dcb8464bf9d7d717776d71a` |
| N64 cold boot B and targeted rerun USB | `e1b8d3527c01227b5daa35356a8f8efd80f501992e6c3e4cfd26d27cb5427b63` |
| Selected Mupen trace | `be6ccf91b3d7a0822bc7834f38d997bd58b9e706890f697b24937f6351317731` |

The exact ROM, USB packets, selected-engine exports and verifier
are archived under the ROM SHA-256.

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
[Fixture](cpu.md#badvaddr-startup-and-retention)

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

## SP status IO_FULL from CPU IMEM stores

ID 1034 isolates SP_STATUS bit 4 with the RSP halted and
SP DMA idle. The motivating standalone WatchLo ROM reported
`00000011` on the pre-arm read after a status reset, PC write,
two IMEM stores and SYNC. Its raw packet SHA-256 is
`9834dee8019c2d7bb1d789cd21f3739f84d5c444863f7437a66204a076c4afa2`.
The independent Accu64 fixture uses private SP words and
never arms WatchLo. [Access matrix](rsp.md#cpu-io-and-sp_statusio_full)

The capture-only ROM SHA-256
`b6a3f695575e70eedb0f379d8208e3ace23bda15991a39b5967f06a7ca675413`
ran on three independent cold NTSC N64 boots with Expansion
Pak, EverDrive-64 X7 and four neutral controllers. Each boot
and each targeted #1034 rerun supplied 780 trials, for
4,680 total. All payload and idle checks passed. Every
unpadded arm ending with an IMEM store returned IO_FULL on
its first read, with the direct, NOP and SYNC forms each
giving 24/24. Every later consecutive status read was clear.

| Unpadded access | Count after the high first read | Count after the clear second read |
| --- | ---: | ---: |
| Single IMEM store | 16–21 | 28–33 |
| Two IMEM stores | 21–27 | 32–39 |
| PC write then two IMEM stores | 25–32 | 37–43 |
| Status reset, PC write, two IMEM stores | 30–37 | 42–49 |

Count starts before the four issue slots. A timestamp
follows each SP_STATUS load, so the table retains read
completion brackets and observer cost. A single IMEM store
was sufficient. PC-only writes, PC after the IMEM writes,
DMEM stores, register-only and read-only controls, and the
idle control all read clear.

At eight extra NOPs, the single IMEM store returned a high
first sample in 18/24 per fence. At 32 NOPs the PC-plus-IMEM
arm was high in 12–18/24, while the full setup remained
high in 24/24 per fence. The full setup's 96-NOP direct
arm had one high first sample out of 24, saved at 66 Count
with the second read clear by 77. In the next cold holdout
the IMEM-pair SYNC arm and PC-then-IMEM NOP arm each had
one high first read at 96 NOPs. The Count samples were 65
and 67, with the second reads clear by 76 and 79. That
holdout exposed an overly strict late-clear check.

The final score requires the repeated unpadded witness,
clear subsequent reads and clear idle, register and
read controls. Delayed first reads after IMEM writes
remain observational. The final scoring rule replays as
a match in all eight earlier reports.

Final ROM SHA-256
`c40923c276bde1215fc85480b224edf953596550b080ea2f3730283ddf1d15e1`,
source `42540a9`. The final cold boot and targeted #1034
rerun both matched with 161 first-read highs in 780 trials.
The 698-row batches had only the known X7 #139 difference.
The linked access and sampling instruction words were
identical across all three capture ROMs.
Qualification used raw USB because OBS was unavailable.
Calibration boot C observed the previously seen port-2
SI response difference in #536, bitmap `0x02`. The next
two cold boots passed #536, and the late-window holdout's
targeted #536 rerun was in range at 42,843 Count.

Selected ares v20 and Mupen64Plus v27 each read IO_FULL
clear in all 780 final trials and scored `0x08`, the
missing early assertion. Their HALT, DMA, payload and
clear controls passed. The ares host export used the
selected machine objects and an extended collection limit.

| Capture | Raw SHA-256 |
| --- | --- |
| Calibration A USB | `4d7539648e7e023ddfd4768e5a3ae95281b6484f774e4b49f0fb68df7d50458a` |
| Calibration B USB | `8c1fa419bb4a4814e11ff930c0eb1879aa9ca3fb009a58dc512711843478cb36` |
| Calibration C USB | `1fb360ca0984ae2bd541138f9673f44bdaff53574867dc230aee4246f76c479b` |
| Late-window holdout USB | `de2138507cd97c207bea48443e35c574dba9fbf675eab59d161b3c932716b3c6` |
| Final scored USB | `cdea08e94d5abf222f4cc3edd14ddb52d920725cf9a0ac5430505e6052b43141` |
| Pinned ares v20 scored trace | `f8a28eba5eff42ea045b4638cbd98907ed75ab54803289bae44640f153044689` |
| Pinned Mupen v27 scored trace | `443208a253b34ec9d6397f844cf159f362f2b3b9a5bcf85976af9333c8d9a8de` |

The exact ROMs, raw packets and independent decoder are
archived under the scored ROM SHA-256.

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
[Fixture](cpu.md#watchlo-physical-address-exceptions)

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

## Quiet refill AI startup

On the exact previously qualified #798/#799 ROM
`acdc7ed897f98b27ad71e03f667e837fab5fdbb013fabf385e8ee82fe354a5f6`,
three physical X7 boots reported AI_LEN `00000000` and
AI_STATUS `01180000` at application entry. Both AI FIFO flags
and MI.AI were clear. #380 reached its already-idle path without
enabling AI. #799 completed all 128 timing samples. The console
observations begin at the application handoff. Earlier writes
are visible in the native observer and exercised separately in
the authored #419 sequence.

A passive AI MMIO log with selected ares v20 machine objects
reproduced the full 4,132,480-byte result export exactly,
SHA-256 `48760f7a445f50c6e55ca9c7b5c483ef2daa4819575e2a94de2d450cd8e450cf`.
These are the logged states immediately after each write.
AI_CONTROL is write-only. DMA enable and FIFO occupancy in
the table come from the native device model.

| Native instruction | AI write | DMA enabled | FIFO entries | Raw MI pending |
| --- | --- | ---: | ---: | --- |
| PIF at `BFC00074` | DRAM_ADDR = 0 | 0 | 0 | `26` |
| PIF at `BFC0007C` | LEN = 0 | 0 | 1, zero bytes | `26` |
| Loader at `807FFA78` | STATUS = 0, ACK | 0 | 1, zero bytes | `20` |

MI.AI was already set during the PIF writes. The loader ACK
cleared it. Ares retained one disabled zero-byte descriptor
through #799. Both setup reads had AI_LEN `00000000`,
AI_STATUS `41100000` (BUSY set, FULL clear), raw MI pending
`00` and mask `02`. The outer page guard filters bit 3 when
LEN is zero and FULL is clear. The shared quiet guard rechecks
raw BUSY/FULL, so #798 completes and #799 reports setup bit 3
with zero samples.

The #418 diagnostic checks disabled zero-length admission
and the bounded drain before acknowledging the descriptor.
#419 adds the cold PIF address/length offer followed by the
loader-style ACK. It explicitly keeps DMA disabled and observes
the FIFO after ACK. The 512-byte control checks that ACK does
not retire occupied work.
[Diagnostic fixture](ai.md#disabled-pif-zero-offer-and-later-ack)

The diagnostic ROM SHA-256 is
`6ae4402fc79e6fced94c9ceb3f9026aa8e25688b18cfa376d9fc847363e73384`,
source `17bb33e`. Two independent NTSC N64 cold boots with
Expansion Pak, X7 and four neutral controllers each completed
691 rows with only the known X7 #139 difference. Both #418
and #419 matched at boot and on targeted reruns. #799 completed
128 samples at boot and on both reruns. The standard and
diagnostic ROMs were verified over USB. OBS was unavailable
for a fresh optical capture.

| #419 arm | N64 BUSY/FULL before offer → before ACK → after ACK → settled | N64 AI_LEN before offer → after offer and through settle |
| --- | --- | --- |
| Zero, prompt ACK | `00 → 00 → 00 → 00` | `00000000 → 00000000` |
| Zero, delayed ACK | `00 → 00 → 00 → 00` | `00000000 → 00000000` |
| 512 bytes, ACK | `00 → 10 → 10 → 10` | `00000000 → 00000200` |

MI.AI followed `0 → 1 → 0 → 0` in all physical arms.
The prompt pre-ACK sample was at 132–138 Count. The delayed
pre-ACK sample was at 5,685,256 Count in all four runs. Both
are measured from immediately before the offer. They are
observations.
The standard witness ROM
`18ff3376af1cc27e0558e5ca3f7aeed691d24f46156ddc116213ed4e6280265c`
also passed the full 689-row batch with the known X7 #139
difference and completed #799 on targeted rerun.

On the diagnostic ROM, selected ares v20 passed #418 and
scored `0x0210` on #419. Both disabled zero offers stayed BUSY
through the settled sample, while MI.AI, FULL and LEN matched.
Selected Mupen v27 scored `0x2042`. Its zero offers lacked MI.AI
and its disabled occupied LEN advanced from `01F8` to `01F0`.
Both engines had zero #799 samples. Ares reported the inherited
AI setup rejection, and Mupen reported `RI_EDGE_TIMEOUT`.

An isolated native experiment on the original ROM retired
only the sole zero-byte descriptor at the PIF LEN write.
It preserved MI.AI and the subsequent ACK. The #799 result
moved from AI setup bit 3 to `RI_EDGE_TIMEOUT` at 9,391 Count
against a 9,375-Count limit, with zero refill samples. The
hardware result supports correcting disabled zero-length
admission in ares and retaining the shared quiet guard.
Accu64 keeps the optional guarded drain for #380. No emulator
build or refill timing threshold changed.

| Capture | USB wire SHA-256 |
| --- | --- |
| Diagnostic boot C | `6bd332fd68b6413250106a2c47d0fd4cb5e40558848056b52aa0c9f52d71e0ae` |
| Diagnostic boot D | `6bd0579a664e57590db86507a9d0fbb67c2c74cc3e963f0b643473122d78eff1` |
| Standard boot | `34bf72bb06aa7be831a4212f6d2231dcede8c0d4ca06f8b6a8d589b850b8fe9c` |

The exact ROMs, captured packets, host observer attestation
and verifier are archived by the #419 diagnostic ROM SHA-256.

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
[Fixture](cpu.md#clean-refills-across-2-kib-rdram-pages)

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
[Fixture](cpu.md#single-edge-packing-holdouts)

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
[Fixture](cpu.md#mixed-cop1-matrix-packing)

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

## RDP device placement holdouts

ROM SHA-256 `854fbe6581e98b2a78f6e5997d570d1b0c4f769eebba4ee06197a00d8eb90eb1`,
source `fbbf68d`, passed two NTSC N64 cold boots with
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
Each 685-row batch had 252 exact matches, 145 timings in range,
263 observations, one expected fault, the known EverDrive #139
difference and 23 planned skips. IDs 1131–1134 matched in both
batches. ID 1134 also matched in both targeted reruns.
Both boots were qualified over raw USB. OBS was unavailable
for a fresh optical capture.
[Fixture](rdp.md#rdram-device-placement-holdouts)

All 256 trials reached the submitted END, raised fresh MI.DP
and cleared it on ACK. Full and footprint color/depth hashes,
interior pixels and outside guards matched at every placement
and mode. The table gives CP0 Count contrasts with image reads,
Z compare and Z update enabled. The tail is raw DP minus
CURRENT at END, bracketed for each arm before subtraction.

| Footprint rows | Contrast | CURRENT at END | Raw DP | DP tail |
| --- | --- | ---: | ---: | ---: |
| 4 | Paired surfaces minus all-lower | +4,773 to +5,020 | +5,130 to +5,324 | +225 to +426 |
| 4 | Exact 2 MiB shift minus all-lower | −50 to +123 | −85 to +89 | −126 to +61 |
| 4 | All-upper minus all-lower | +5,057 to +5,279 | +5,415 to +5,586 | +225 to +428 |
| 4 | All-upper minus paired surfaces | +177 to +433 | +197 to +400 | −77 to +105 |
| 16 | Paired surfaces minus all-lower | +16,626 to +16,871 | +17,807 to +18,002 | +1,006 to +1,238 |
| 16 | Exact 2 MiB shift minus all-lower | −153 to +95 | −113 to +35 | −115 to +103 |
| 16 | All-upper minus all-lower | +16,753 to +17,049 | +17,851 to +18,150 | +1,017 to +1,224 |
| 16 | All-upper minus paired surfaces | −20 to +345 | −56 to +311 | −118 to +116 |

Moving both surfaces together reproduced nearly all of the
original all-upper delay while the list and texture stayed
on the lower device. A full 2 MiB shift changes the device
at fixed local offsets and leaves the timing near all-lower.
Whether color and depth share a device alone cannot explain
the difference between these layouts. Turning off Z compare
and update changes the paired-surface contrast to a small speedup, even
though the timed far-Z fill remains. The internal page and
bank mapping remains open.

The other modes give these raw DP contrasts from the
corresponding all-lower arm.

| Footprint rows | Disabled mode bits | Paired surfaces | Exact 2 MiB shift | All-upper |
| --- | --- | ---: | ---: | ---: |
| 4 | Image read | +3,004 to +3,153 | −49 to +99 | +3,920 to +4,061 |
| 4 | Z compare and update | −965 to −767 | −57 to +61 | −63 to +49 |
| 4 | Image read, Z compare and update | −480 to −303 | −122 to +60 | −95 to +89 |
| 16 | Image read | +11,211 to +11,534 | −126 to +5 | +12,180 to +12,380 |
| 16 | Z compare and update | −560 to −429 | −51 to +81 | −91 to +81 |
| 16 | Image read, Z compare and update | −387 to −123 | −78 to +181 | −104 to +122 |

Pinned Mupen64Plus v27 and ares v20 both passed #1134's
functional checks on the same ROM. Their signed CURRENT and
raw DP shifts for every height, layout and mode included zero.
The ares host export extended the packet collection limit using
the pinned machine objects. Raw brackets, the all-upper versus
exact-shift comparison and signed native differences from
hardware are in the archive.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `b015d41e15e74f0142137b5a7640730a21b12073e594259d0b3292b047da2719` |
| N64 boot B USB | `2261a7a3ad4755d0eeae17379be46c634768d1b60e61848f71fedfbffc8296fc` |
| Pinned Mupen64Plus v27 trace | `35e8e1ede6a69672816b4f3bf0cae0d0cf233c7ce1dfc00976a23007a6bfce67` |
| Pinned ares v20 trace | `919b372b86a6c1ac79634deabf3b879b9f8566db3bea8580c7338dea30e21cba` |

The exact ROM, USB captures, topology receipt, native pins and
comparison scripts are archived by the ROM SHA-256.

## RDRAM placement isolation

ROM SHA-256 `073b2b06faf58fdbcb759d82c88567bea4233c5926dcad7e0d976645590e5f68`,
source `2094935`, ran on two NTSC N64 cold boots with Expansion
Pak, EverDrive-64 X7 and four neutral controllers. Both 684-row
batches had 251 exact matches, 145 timings in range, 263
observations, one expected fault, the known EverDrive #139
difference and 23 planned skips. IDs 1131–1133 matched in both
batches. ID 1133 matched in both targeted reruns.
Both boots were qualified over USB. The OBS capture service
was unavailable for a fresh optical capture.
[Fixture](rdp.md#rdram-placement-isolation)

All 240 trials across the batches and targeted #1133 reruns
reached END, raised and acknowledged fresh MI.DP, and matched
the color, depth, footprint and guard witnesses. The following
CP0 Count brackets subtract the matched all-lower arm in each
visit with image reads, Z compare and Z update enabled.

| Footprint rows | Moved region | CURRENT at END | Raw DP | DP tail |
| --- | --- | ---: | ---: | ---: |
| 4 | List | −804 to −549 | −756 to −580 | −119 to +92 |
| 4 | Texture | −66 to +132 | −72 to +113 | −106 to +89 |
| 4 | Color | −6,272 to −6,049 | −6,221 to −6,053 | −75 to +103 |
| 4 | Z | −5,567 to −5,352 | −5,561 to −5,370 | −119 to +89 |
| 4 | All four | +5,065 to +5,255 | +5,443 to +5,559 | +233 to +428 |
| 16 | List | −474 to −276 | −454 to −328 | −102 to +90 |
| 16 | Texture | −81 to +157 | −76 to +152 | −101 to +102 |
| 16 | Color | −18,658 to −18,396 | −18,651 to −18,430 | −76 to +103 |
| 16 | Z | −18,129 to −17,897 | −18,088 to −17,920 | −74 to +103 |
| 16 | All four | +16,729 to +17,023 | +17,897 to +18,179 | +1,073 to +1,238 |

Color and depth moves each shortened the measured list. Moving all
four regions lengthened it. The individual placement effects do
not add up to the all-upper effect. The texture-only brackets
include zero for both heights. DP tail is the separately
bracketed time from CURRENT reaching END to raw MI.DP.

Disabling image reads reduced the size of the color-only and Z-only
effects. Disabling Z compare and update brought the Z-only contrast
within the polling brackets at both heights. The control arms
reported these raw DP contrasts in Count.

| Footprint rows | Disabled mode bits | Color only | Z only |
| --- | --- | ---: | ---: |
| 4 | Image read | −3,958 to −3,817 | −4,041 to −3,881 |
| 4 | Z compare and update | −959 to −815 | −57 to +79 |
| 4 | Image read, Z compare and update | −470 to −306 | −125 to +123 |
| 16 | Image read | −12,282 to −12,080 | −12,417 to −12,213 |
| 16 | Z compare and update | −635 to −334 | −147 to +63 |
| 16 | Image read, Z compare and update | −409 to −143 | −126 to +81 |

The guest scores timing only with both traffic modes enabled.

Pinned Mupen64Plus v27 and ares v20 both scored `0x0FC3F300` on
the exact ROM. All surface, guard and device checks passed. All
timing misses came from the list, color, depth and all-upper
contrasts. The signed native contrasts, their deviations from
the N64 envelopes and the full timing brackets are in the archive.
The ares host export used the selected machine objects with an
extended packet collection limit.

| Source | Raw SHA-256 |
| --- | --- |
| Unscored N64 calibration USB | `98fea37b74149947020f90708a8ba10c7c36875044c2eb0edb0208790cde9f50` |
| Scored N64 boot A USB | `4db3d8f1f57a072b70863879c0f64f29334ac302d29f20ab35ef06e3410da7ab` |
| Scored N64 boot B USB | `e0ed323dc44b81df41c9b423ce28466f1c127558dc28f688869007b364ca9062` |
| Pinned Mupen64Plus v27 trace | `d8c20674396873e2e9af83a57d6e0d86411390a95a404de5acab3d79916d3c18` |
| Pinned ares v20 trace | `083a5ba488a5b03d75e869a74c338c6f87f6d68fbb46c06b541a07fa2404ce88` |

The exact ROMs, raw USB, native traces, build identities,
verification scripts and earlier two-layout #1131 receipts are
archived by the scored ROM SHA-256.

## Framebuffer reads and Z traffic

ROM SHA-256 `9fb7dee4383c3099a6aa0b412392647db08ac466b65b43183bcb4c155825b021`,
source `ca0c4c8`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 683-row batches
had 250 exact matches, 145 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23
planned skips. #1131 and #1132 matched in both batches and both
targeted #1132 reruns. The qualification used raw USB. OBS stopped
at its crash-recovery prompt before new optical frames could be
captured. [Fixture](rdp.md#framebuffer-reads-and-z-traffic)

All 64 trials across the batches and targeted reruns reached END,
raised and acknowledged fresh MI.DP and matched the original
standalone ROM's mode-specific color and depth witnesses. The
outside guards retained both clear values. With Z disabled, the
full depth surface matched its far-clear hash. The color hash of
the no-Z read-on mode distinguished it from the other modes at
each height.

| Footprint rows | Z | N64 CURRENT contrast | N64 raw DP contrast | ares v20 raw DP contrast |
| --- | --- | ---: | ---: | ---: |
| 4 | Enabled | +11,196 to +11,399 | +11,595 to +11,752 | +5,910 to +6,014 |
| 4 | Disabled | +9,213 to +9,422 | +9,507 to +9,673 | +5,910 to +5,971 |
| 16 | Enabled | +41,393 to +41,621 | +42,749 to +42,937 | +23,807 to +23,869 |
| 16 | Disabled | +37,120 to +37,427 | +38,327 to +38,596 | +23,794 to +23,856 |

The intervals are signed image-read-on minus read-off brackets
in CP0 Count. With Z enabled, the N64 raw DP read cost increased
by +1,975 to +2,236 Count at four rows and +4,153 to +4,537 at
16 rows. Ares's corresponding interaction brackets include zero.
With Z enabled, its shortfall against N64 was 5,581–5,842 Count
at four rows and 18,880–19,130 at 16. Mupen64Plus v27's raw DP
read contrasts ranged from −11 to +57 Count. Both pinned engines
ran the exact scored ROM, matched the image and device checks,
and scored `0xFF00` for the eight timing misses. The raw archive
contains absolute timings for all modes and both Z contrasts.

| Source | Raw SHA-256 |
| --- | --- |
| Original standalone N64 packet | `fd7ddace86a79a220032f32a46e243e51118e9d19ab1a1fcc4aaa4754f24c8fd` |
| Unscored N64 calibration USB | `2b4c2104698401a230e23e345139de3618e64977a74773780e08526beccd0c0f` |
| Scored N64 boot A USB | `8eece2b919e9832cdfec1e919aab340c98459837867ee8b85050f35d67e697fa` |
| Scored N64 boot B USB | `53b1b3177a9338923164bb294b73c68fb641dd99127554bfe8197caf32316a1b` |
| Pinned ares v20 trace | `a6c459dd8d9ad89fadbc61ddc5e5b1c2f1b8535dd17caf2e33ea695fd523b7ac` |
| Pinned Mupen64Plus v27 trace | `8d2cbfc307633426ccad52bad83fdd8e14b6b73cb0d61a9cead71bbf1b3875fa` |

The exact ROMs, USB captures, original standalone receipts,
pinned component hashes and signed comparisons are archived by
the scored ROM SHA-256.

## Repeated opaque triangles

ROM SHA-256 `7d36745644610889289a0f585760733f06ef9bda8d4f0d9e088269fe0bc4b06b`,
source `0998969`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 682-row cold
batches had 249 exact matches, 145 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23
planned skips. #1131 also matched in both targeted reruns. Boot A
supplied the three verified optical packets. The #24 USB round trip
measured 129 Count and #524 detected four controllers.
[Fixture](rdp.md#repeated-opaque-triangles)

All 32 trials across the cold batches and targeted reruns matched
the original fixture's full-surface and footprint color and depth
hashes and interior pixel pairs. The command list at `270000` ended
at `272CB0`. All trials reached END and raised a fresh, independently
acknowledged MI.DP with SP halted. The absolute Count brackets from
the CPU END write were as follows.

| Footprint rows | N64 CURRENT reaches END | N64 raw MI.DP | ares v20 CURRENT / DP | Mupen64Plus v27 CURRENT / DP |
| --- | ---: | ---: | ---: | ---: |
| 4 | 72,615–72,777 | 74,076–74,247 | 77,723–77,816 / 79,279–79,351 | 2,659–2,675 / 2,874–2,920 |
| 16 | 191,438–191,641 | 196,720–196,902 | 174,983–175,026 / 179,671–179,702 | 2,659–2,670 / 2,874–2,884 |

The N64 16-minus-4-row raw DP contrast was +122,511 to +122,787
Count across matched orders. Interleaved-minus-grouped raw DP
brackets were −118 to +51 Count for four rows and −115 to +102 for
16. These signed observations retain the sampling spread across
visits. The result scores the absolute CURRENT and DP brackets for
both sizes. The four-row bands are 71,500–74,500 and 73,000–75,900
Count. The 16-row bands are 189,500–194,500 and 194,500–200,000.

Both selected emulators ran the same ROM and matched all image and
device checks. Their result `0xCC` marks the four timing misses.
Ares raw DP was +5,032 to +5,275 Count against the console at four
rows and −17,231 to −17,018 at 16 rows. Mupen's size contrast was
−46 to +10 Count. The 4 MiB Mupen smoke run also completed all arms
with the expected images.

Placement was measured separately. The heap-allocated calibration
initially put both surfaces below 4 MiB and moved Z above that
boundary on the targeted rerun. Its raw DP moved from about 74,100
and 196,900 Count to about 63,000 and 171,000. A fixed lower
base-RDRAM placement was repeatable at 68,573–68,776 and
178,712–178,876 Count. The scored fixture pins color to `260000`
and Z to `280000` in upper base RDRAM. These are the measured
placements for this list.

| Source | Raw SHA-256 |
| --- | --- |
| Original standalone N64 packet | `bcb1438cd5430026e39aeda98a3ae1f707dbbd028ee0f3b791123d5de01584ad` |
| Scored N64 boot A USB | `4b168bd8349045dc90e7e22cfdc4fb5f614fee5915adc8e8bcd289898a03bfcb` |
| Scored N64 boot B USB | `c1730210fe961a03843a6638c7b607c1e6c8f7e7a6e38009ceae31955517832e` |
| Pinned ares v20 trace | `40a64818e643fa620dbc51eb43e101f235a74aa8e94dc587e1b7ab48ecb22799` |
| Pinned Mupen64Plus v27 trace | `743a168e962ac545cf9867c55075e2aa7b26976bcc8a3d8279d6f74efea4733d` |

The exact ROMs, raw and optical captures, pinned component hashes,
placement diagnostics and the signed comparisons are archived by
the scored ROM SHA-256.

## SetTextureImage width during LoadBlock

ROM SHA-256 `a502298f43ad4c86215a3b87ae3b844ba8ffab4a098f205f580fedad786b6e65`,
source `77f8448`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 681-row batches
had 248 exact matches, 145 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23 planned
skips. The targeted #1129 rerun also passed on each boot. Boot A supplied
all three verified optical packets. The #24 USB round trip measured
129 Count and #524 detected four controllers.
[Fixture](rdp.md#settextureimage-width-during-loadblock)

Each arm ran sixteen 2,048-byte RGBA16 LoadBlocks at DXT 256 from
the same aligned source, with S and T both zero. The SetTextureImage
word was `FD100000` for width 1 and `FD10001F` for width 32.
Every pair had the same width-masked command signature `2C0F3CF6`.
All 32 arms across the cold batches and targeted reruns verified
the source, both sets of guards and all 1,024 texels in the untimed
COPY readback. The readback signature was `C0908DC5` in each arm.

| N64 image width | END accepted, Count | CURRENT reaches END, Count | Raw MI.DP, Count | TMEM increment |
| --- | ---: | ---: | ---: | ---: |
| 1 | 0–116 | 4,686–4,858 | 10,869–11,035 | 13,388–13,494 |
| 32 | 0–117 | 4,692–4,858 | 10,858–11,027 | 13,368–13,494 |
| Paired width 1 minus 32 | −117 to +116 | −170 to +127 | −123 to +109 | |

The Count brackets are relative to the sampled END write. The
paired envelopes include zero for all three edges. The width 1
score was 10,948 and 10,964 Count in the cold batches, then 10,942
and 10,932 in the targeted reruns. The timing band is 10,500–11,400
Count. The separate #1128 matrix also passed in both cold batches.

On the exact scored ROM, pinned Mupen64Plus v27 and ares v20
verified the same texture and guard data at both widths. Their
width 1 raw-DP scores were 36 and 79 Count, respectively. The
signed raw-DP brackets relative to the width 1 console envelope
were −11,030 to −10,790 Count on Mupen and −11,030 to −10,722
on ares. Both emulators had zero TMEM increment at both widths.

| Source | Raw SHA-256 |
| --- | --- |
| Unscored N64 calibration USB | `c9a2afa265b43a400811e19a96d0c23804662f82bd0eb061c7bb8960f55d9dc4` |
| Scored N64 boot A USB | `416f40432437fd9bd4798d9d6d6ae2d516b3d9fd329e2e40683506609ea8d3ed` |
| Scored N64 boot B USB | `0bf52a00b5c1e7a4485faf7d92422c475594ef6162d9409289493617a57bf75e` |
| Pinned Mupen64Plus v27 trace | `7d3c19b8ffb2e6060ed735c69242c54beb64280dd06033d88896c2aa8fb84423` |
| Pinned ares v20 trace | `4f1b02f48c5ce4e11a52f479fb4b91c34c1fbf95a843f71d91296102db47de7c` |

The two exact ROMs, raw captures, component hashes and the signed
pair comparisons are archived by the scored ROM SHA-256.

## Nonzero-DXT texture-load timing

ROM SHA-256 `57ccf0a69f28c23b854e4611229f7f6933dcdc52dc74307a489b8a6dfdb5b61f`,
source `b54b05c`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 680-row cold
batches had 248 exact matches, 144 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23
planned skips. Both targeted #1128 reruns also passed. Boot A supplied
the three verified optical packets. The #24 USB round trip measured
129 Count and #524 detected four controllers.
[Fixture](rdp.md#nonzero-dxt-texture-load-timing)

All 96 arms per matrix completed with the expected framebuffer and
source data, guards and individual ACKs. The two cold batches and
their two targeted reruns contribute to these signed
LoadBlock-minus-LoadSync brackets in CP0 Count.

| DXT | Tail, 16 × 2,048 bytes | CURRENT at END | Raw MI.DP | TMEM increment in load arm |
| --- | --- | ---: | ---: | ---: |
| 256 | No draw | +4,465 to +4,711 | +10,405 to +10,612 | 13,352–13,500 |
| 256 | Dependent COPY | +4,450 to +4,643 | +10,371 to +10,570 | 13,386–13,458 |
| 512 | No draw | +4,399 to +4,676 | +10,344 to +10,599 | 13,358–13,462 |
| 512 | Dependent COPY | +4,425 to +4,681 | +10,395 to +10,590 | 13,394–13,464 |

END-acceptance contrasts overlapped zero in all four long-arm
envelopes. TMEM increments were zero in the LoadSync-only arms.
Across both DXT settings and tails, 16 repeats at 128 bytes added
+711 to +965 Count to raw DP. The 512-byte holdout added +2,651
to +2,884. The scored DXT 512 no-draw midpoint was +10,440 and
+10,458 Count on the cold batches, then +10,472 and +10,481 on the
targeted reruns. Its acceptance band is +9,900 to +11,200 Count.
The separate #1100 linear control scored +10,520 and +10,521
on these boots.

Pinned Mupen64Plus v27 and ares v20 produced the expected pixel
and guard values on the exact scored ROM. Both returned zero TMEM
counter increments. Their #1128 scores were −13 and −8 Count, and
their paired brackets overlapped zero at both DXT settings with
either tail. For the scored DXT 512 geometry, the signed raw DP
differences from the console envelope were −10,680 to −10,291
Count on Mupen and −10,737 to −10,217 on ares. Both reported zero
for the #1100 score.

| Source | Raw SHA-256 |
| --- | --- |
| Unscored N64 calibration USB | `ad287c82d1d85ab97e4cb32c5261dd0029b387ed52787c6c93f578d0cf70d128` |
| Scored N64 boot A USB | `b115f095fb8a71be9b70cb1c5077b9fbadc3e880cfaf5e70ae84abe292d35204` |
| Scored N64 boot B USB | `60749793f70efb1318c4455eb1bc89c556a5fa7ec09cae5b2b2b38e1c5ec3256` |
| Pinned Mupen64Plus v27 trace | `9f59e33897b233e6de73da3c0b96cfbea0c42119b4bdbe7e7fb5df763e1c69ed` |
| Pinned ares v20 trace | `bc0fc717b4801c8f047e350ee93312d01d0addcebe6b7ee6cb3f6712726e4a39` |

The exact ROMs, sampled Count brackets, raw counter snapshots,
emulator component hashes and signed per-pair comparisons are
archived by the scored ROM SHA-256.

## Mapped triangle fetch during FREEZE

ROM SHA-256 `6ae3d49ab04bb946f0864e8fe446bace34e5b564932525d7b6d5c4e653f61088`,
source `a808937`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 679-row cold
batches had 248 exact matches, 143 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23 planned
skips. The targeted #1127 reruns matched all 16 trials on each boot.
Boot A supplied all three optical packets, which matched USB. The #24
round trip measured 129 Count and #524 detected four controllers.
[Fixture](rdp.md#mapped-triangle-fetch-during-freeze)

The five frozen arms at 42–50 NOP slots advanced CURRENT inside the
triangle on each boot. At 46 slots the RSP sampled `3F1808 → 3F1828`
and STATUS `1E2`. The CPU saw the original END at `3F1878/E2`, then
the successor END and CURRENT at `3F3038/E2` while frozen. Both targets
stayed grey and raw MI.DP stayed clear. Thaw produced the original
marker, followed by raw MI.DP at STATUS `C0` while the successor was
still grey. The CPU acknowledged DP and repeated only END. A fresh DP
arrived with the successor marker and the settled state was
`3F3038/80`. Both surface guards held. The original standalone
END-only ROM `50e0dfd0…` recorded the same order. The isolated
46-slot packets and the earlier duplicate-START control retain the
intermediate CMD_BUSY witness.

| Freeze-arm interval in CP0 Count | N64, two boots | Selected ares v20 | Selected Mupen64Plus v27 |
| --- | ---: | ---: | ---: |
| Thaw to first observed post-thaw DP | +207 to +284 | +250 to +322 | −75 to +110 |
| END-only write to fresh DP | 0 to +204 | −253 to +209 | Unobserved |
| First observed post-thaw DP to fresh DP | +342 to +612 | +169 to +623 | Unobserved |

These are conservative bounds from CPU reads around the writes and
polls. A negative lower bound can result from an overlapping bracket.
At the matched 46-slot setting, ares differs from the N64 by +25 to +99
Count for thaw to first DP. It preserves the draw and IRQ order, yet
holds both range latches and does not fetch through the successor END
during FREEZE. It scores `0x82`. Mupen draws and raises raw DP during
FREEZE, then shows both markers with the first observed DP after thaw.
The post-thaw bracket is −315 to −98 Count from the first N64 post-thaw
bracket at 46 slots. Its event already includes the successor and it
scores `0xBE`. Both engines finished all 16 arms and preserved the
final cursors and guards.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `6826f77a39d0502675bdbd58b772630b5c11aa5b247ae91a22fe43d1f7cb0b69` |
| N64 boot B USB | `dda34c49be398fa5c1c1efcb0760ee436e4fb9f35702ac46bbd6d8feb29979e0` |
| Selected ares v20 trace | `de722bc894b159f1c2bf5bc77ea9d1d04def7bb48fad817cfb20cc438b58947c` |
| Selected Mupen64Plus v27 trace | `8278c24f508ce96b2a32e60a01835d91063065c9a1fc3159d8727476369529b2` |

The ROM, USB and optical captures, standalone reference packets, exact
emulator component hashes, raw trials and signed per-slot comparisons
are archived by ROM SHA-256.

## SI, prior DP and the second VI notification

ROM SHA-256 `b60ca1cb8ecca733224c02ed2e328e188c3fce7effa5d3be103499f71cce655e`,
source `57909f3`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 678-row cold
batches had 248 exact matches, 143 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 22
planned skips. #380, #1026 and #1033 matched. Both targeted #1033
reruns matched. The optical report from boot A agreed with USB.
The #24 rerun measured 129 Count and #524 detected four controllers.
[Fixture](si.md#si-prior-dp-and-the-second-vi-notification)

A separate unscored console boot established the order before it
was added to the guest assertion. The matched workload predicts
VI 2 from the first raw VI and the immediately measured field
period. It schedules raw SI about 1,300 or 24,000 Count before
that edge using an independent SI latency measurement. The
outstanding and drained schedules submit the same RDP END about
1,850 or 32,000 Count before the predicted edge, respectively.
The scored boots measured periods of 783,520–783,524 Count and
SI read-to-raw-IRQ brackets of 55,958–56,086. The traces retain the actual per-arm SI write, END, raw VI
and scheduled targets.

| N64 arm | Raw MI.SI relative to VI 2, Count | Raw MI.DP relative to VI 2, Count | Second token |
| --- | ---: | ---: | ---: |
| Near SI, outstanding DP | −1,379 to −1,182 | +854 to +1,041 | 3 |
| Near SI, drained DP | −1,363 to −1,195 | −29,277 to −29,163 | 2 |
| Early SI, outstanding DP | −24,090 to −23,925 | +853 to +1,063 | 3 |
| Early SI, drained DP | −24,102 to −23,875 | −29,308 to −29,174 | 2 |

In all 48 scored trials SI was acknowledged before VI 2.
In the outstanding arms, DPC_STATUS was `0E0` or `0E8` at
that edge. The VI service found token 1 still in the mailbox,
dropped token 2 and later posted token 3. The first take
followed the DP ACK and initiated the wait that received token 3.
In the drained controls DPC_STATUS was `080`. Both acknowledgements
preceded the first take and the mailbox accepted token 2.
All trials verified the controller reply guards, painted corners,
terminal CURRENT and individual acknowledgements.

Pinned ares matched. Its outstanding DP bracket was +1,533
to +1,673 Count across the two SI phases, +470 to +820 Count
against the physical envelope. Sealed Mupen64Plus v27 scored
`0x00200020`. It raised DP at −1,833 to −1,765 Count in the
outstanding arms, a signed difference of −2,896 to −2,618
against the console. Its near SI completion stayed at −1,330
to −1,242 Count in the outstanding arm. The mailbox accepted
token 2 in all four arms. This is the ordering of the authored
workload and its software consumer.

| Source | Raw SHA-256 |
| --- | --- |
| Unscored N64 calibration USB | `799a5780b9e1b754a5017a4d83dd716566a210217708506293d6edf402aca95b` |
| Scored N64 boot A USB | `678e249773851270cb3eeba9156fa11d048d628d95a59e6c34e231acb0987224` |
| Scored N64 boot B USB | `094bebbb17a153c0eb25e49873b3e805be2fbf08b5b6233f876d6a518284790c` |
| Pinned ares trace | `2bcd35af9091ed10c63c2494d56ead4390c9c90bd6c66b373c164e2c0461dd9d` |
| Sealed Mupen64Plus v27 trace | `d8b4d0d39e726d29828b45580dbeabafb9224b1fce1b9a20cd30b6ed1ce91732` |

The exact ROMs, original unscored source patch, raw packets,
pinned component hashes and signed brackets are archived by ROM
SHA-256.

## Tagged COPY16 render line pitch

ROM SHA-256 `ceaf8a26886d5ebc31f3c30699f9c15f9120473ea56a0d8742b0307678c39f6e`,
source `f0d55f0`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The first boot ran
the LINE=2 control #1110 and the second ran #1126 with LINE=3.
Both targeted arms matched. Each 677-row cold batch had 247 exact
matches, 143 timings in range, 263 observations, one expected
fault, the known EverDrive #139 difference and 22 planned skips.
The first boot supplied the three verified optical screenshots.
Its #24 USB timing roundtrip measured 130 Count and #524 detected
four controllers. [Fixture](rdp.md#tagged-copy16-render-line-pitch)

The final render SetTile word was `F5100400` in #1110 and
`F5100600` in #1126. Each primer read back all 2,048 seed A tags
with zero mismatches and zero guard changes. The prefix
FullSync posted DP and drew the first marker in both arms.
The covered Z-off triangle fetched through END `379300` and
settled at STATUS `0E0` with raw MI.DP clear through one
second. The leading guard and trailing marker stayed at
`18631863`. Each arm gave the same two eight-pixel rows at
the 100 ms and one-second checkpoints.

| Render LINE | Row 0 RGBA16 words in pixel order | Row 1 RGBA16 words in pixel order |
| --- | --- | --- |
| 2 | `EC25 EC35 EC05 E555 F285 F295 F2A5 EBF5` | `1863 1863 1863 1863 1863 1863 1863 1863` |
| 3 | `ABC5 ABD5 ABE5 A515 B245 B255 B265 ABB5` | `1863 1863 1863 1863 1863 1863 1863 1863` |

| Render LINE | TMEM halfwords for pixels 0–3 | TMEM halfwords for pixels 4–7 | Corresponding group deltas |
| --- | --- | --- | --- |
| 2 | `6C2 6C3 6C0 655` | `72A 72B 728 6BD` | `+68 +68 +68 +68` |
| 3 | `2BE 2BF 2BC 251` | `326 327 324 2B9` | `+68 +68 +68 +68` |

All addresses and deltas in the table are hexadecimal halfwords.
LINE=3 moved all eight decoded addresses by −0x404 and preserved
the +0x68 advance between the two groups in every lane. A
13-row-pitch advance predicts +0x9C at LINE=3. The observed
advance stayed fixed for these two arms. The new test keeps the
LINE=3 address values and deltas as telemetry.

| Source | USB wire SHA-256 |
| --- | --- |
| LINE=2 cold boot | `2c6731ddd4795addbed77e87a76c6802a5c41212c4ebc426f3e73aea4b1e424c` |
| LINE=3 cold boot | `638891c7786ac0ff8cb2c741442ccfa00814261369ec07890479f7855210e98b` |

The exact ROM, raw packets, decoded addresses and verifier are
archived by ROM SHA-256.

## Prior RDP completion at SP release

ROM SHA-256 `c4f8ad4276e5ede9dc2d2f411ace73b8dbad25e2e3f9a36dc4318328eb20006d`,
source `8e00231`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 676-row cold
batches had 247 exact matches, 143 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 21
planned skips. #389, #1020 and #1032 matched in both cold batches.
The targeted USB reruns of #1032 and #1020 matched. Boot A's optical
summary, first results page and timing detail agreed with USB.
The #24 timing rerun measured 130 Count and #524 detected four
controllers. [Fixture](rsp.md#prior-rdp-completion-at-sp-release)

Both arms reached the same END before SP release. At that boundary
the outstanding arm held DPC_STATUS `0E8`, including CMD_BUSY,
with raw MI.DP clear. It reached `080` at the first raw DP
observation while the RSP was running. The drained arm held
`080` with the old DP already acknowledged. SP BREAK and its
distinct acknowledgement followed release in both arms. The CPU
verified the fill, RSP checksum `0000E000` and terminal PC `53C`.
All 24 trials used the same sampled VI half-line and AI_LEN zero.

| N64 observation relative to SP release | Drained, Count | Outstanding, Count |
| --- | ---: | ---: |
| Age of the END write | 6,788–6,885 | 874–1,154 |
| First raw MI.DP | −4,200 to −3,955 | +1,749 to +2,404 |
| CPU DP ACK | −4,088 to −3,733 | +1,861 to +2,566 |
| First raw MI.SP | +24,503 to +24,693 | +24,522 to +24,760 |
| CPU SP ACK | +24,678 to +24,819 | +24,663 to +24,888 |

The signed SP edge contrast, outstanding minus drained, was −129
to +214 Count. Direct brackets from END to raw DP were
2,668–2,838 Count in the drained arm and 2,695–3,460 in the
outstanding arm. Each raw edge is bracketed by the last clear and
first set samples. The software ACK write has its own bracket.
The score checks order and state, leaving the Count ranges as
telemetry for this authored workload.

The current selected ares matched. Its outstanding raw DP
bracket was +2,409 to +2,551 Count, a signed difference of
+5 to +802 against the N64 range. The current selected Mupen
retained the fill and SP program checksum. All three outstanding
launches showed DPC_STATUS `080` and MI.DP already pending.
Its raw DP bracket was −998 to −53 Count, a signed difference
of −3,402 to −1,802. The CPU still acknowledged DP after
release, at +40 to +168 Count. The score was `0x1600`.
The archived Mupen v26 component set from the motivating game
receipt produced a byte-identical 984-byte trace on this ROM.
The archive retains both component sets and the original v26
component attestations.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `13bdb9485e0b1bf068fda6de669ec9d6edbd3cb771338a2f737cb99b9683d027` |
| N64 boot B USB | `ccebf3acc386d2a46fc082d3b4e54c3a635fa4082c127a2621af69f496c067dc` |
| Current selected ares trace | `4a4aaff84212124e9da6bd84a5a1cf48bf05e5411239048bb1942402c34ee747` |
| Current selected Mupen64Plus trace | `413af2734b6bf429bb63aa03de5806b0cc04531c0524863d9652454716b8845f` |
| Game-receipt Mupen64Plus v26 trace | `413af2734b6bf429bb63aa03de5806b0cc04531c0524863d9652454716b8845f` |

The exact ROM, signed brackets, emulator component pins
and optical packets are archived by ROM SHA-256.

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
[Fixture](rdp.md#startup-tmem-readback)

## Startup TMEM across X7 cold boots

Three ordinary USB launches used the same NTSC N64, Expansion Pak,
EverDrive-64 X7 with OS 3.11, and four neutral controllers. Each
power-off interval was just over five seconds. The study ROM was
`bffba728758a2a1cb4bd72cbc01bd66b2626732a20ef93d5bc4f7e12ed0d818f`.
The startup TMEM observation used ID 1113 in these captures and
uses ID 1125 in the current suite. It read all 4 KiB before the
Accu64 batch. Each boot batch had the known ID 139 exception and
no unexpected outcomes.

| Launch | FNV-1a | x=3 source | x=5 source | x=7 source |
| --- | --- | --- | --- | --- |
| Ordinary 1 | `5E55CABA` | `E10D` | `B4FE` | `AFFF` |
| Ordinary 2 | `FB110E9B` | `E10D` | `B4FE` | `AFFF` |
| Ordinary 3 | `84D67C6D` | `E10D` | `B0FE` | `AFFF` |
| Earlier unseeded #1104 output | | `E10D` | `B0FE` | `AFFF` |

The three pairs of ordinary dumps differ by 575–884 bits out of
32,768, across 512–723 of the 2,048 halfwords. The x=5 source
varied by bit 10. The same capture was returned by `RUN 1113`
after the batch on the first boot.

On a fourth cold boot, a volatile hook at the X7 handoff loaded a
known pattern into both halves of TMEM immediately before the
unchanged cartridge startup. ID 1113 returned all 2,048 loaded
halfwords exactly, with fingerprint `E1813BC5`. The handoff can
pass through existing TMEM contents. These runs used the X7
throughout, so the contribution of the stock menu to the ordinary
samples is unresolved. [Fixture](rdp.md#startup-tmem-readback)

The captures, ROMs, hook source and comparison tool are archived
as `tmem-startup-bffba728758a` under the Accu64 validation runs.
Two ordinary cold boots of the rebuilt ROM yielded another 534
differing bits and repeated the two x=5 values. The ares v17 cold
launch observed `76EFDDC5`, the fingerprint of a 4 KiB zero image.

A separate run of #1102 followed by #1110 reproduced a readback
failure in both the original and rebuilt fixtures. All 2,048 tags
differed with intact guards. The rebuilt fixture read tag 16 at
index 0. Selecting separate tile descriptors and fencing the upload
with FullSync also reproduced the shift. The tagged tests use a
fresh boot for each arm. The archive retains the sequencing captures.

## Deferred FullSync with an unread FIFO tail

ROM SHA-256 `b1fc2251c64ea99bab0a6bd6cc0484a6172d4ec1c90469df30be7142550bb23d`,
source `9e1c45e`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 675-row cold batches had
246 exact matches, 143 timings in range, 262 observations, one expected
fault, the known EverDrive #139 difference and 22 planned skips. #1031
matched in both batches. Both targeted #1124 runs matched all four arms.
Boot A's three optical packets agreed with the USB packets. The #24
roundtrip measured 129 Count and #524 detected all four controllers.
[Fixture](rdp.md#deferred-fullsync-with-an-unread-fifo-tail)

Both deferred unread arms held CURRENT at list offset `0F0`
through the equal END. The equal END left both pending flags
set with STATUS `762` and raw MI.DP clear. After CLR_FREEZE,
CURRENT advanced to `C00` and raw MI.DP rose. The settled status
was `740` before and after DP ACK. That retains DMA_BUSY,
CMD_BUSY and both valid flags with PIPE_BUSY clear. The old END
stayed at `1800` relative to the old list. The fresh recovery range
reached `1808` and posted its own acknowledged FullSync. All
surfaces and guards matched, with SP halted throughout.

| Arm | N64 first raw DP relative to release, Count | Settled CURRENT offset / STATUS |
| --- | ---: | --- |
| Empty tail | Clear through +4,276 | `008 / 0A8` |
| Unread tail, NOP in the fill slot | 760–826 | `C00 / 740` |
| Unread tail with fill | 1,867–1,930 | `C00 / 740` |
| Direct fill, release at the END write | 1,923–1,992 | `C00 / 140` |

The paired fill-minus-NOP change was +1,041 to +1,170 Count.
Deferred fill minus direct fill was −124 to +7 Count across
both boots. These intervals subtract both endpoints of the
release bracket. The guest scores ordering, state and rendered
data. The Count differences remain measurements. A shorter
calibration list reached END and released the pending flags,
while the retained post-FullSync NOPs in the final fixture
keep the old fetch frontier inside the private range.

Selected ares v19 raised raw DP in both deferred arms by the
first post-release poll and settled at `700`. This specific
legal list reproduces the missing CMD_BUSY with synthetic
commands and no palette load. Its signed raw-DP difference
was −831 to −551 Count for the NOP tail and −1,935 to −1,658
for the fill tail. Selected Mupen64Plus v25 passed the direct
fill and posted its recovery DP. STATUS remained `680`
at the recovery cursor and the remaining arms were unobserved.
The direct raw DP bracket was 702–761 Count, a signed
difference of −1,290 to −1,162 Count from hardware.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `8b0281119a577f3df1921f6307caf57fc3f661f4b3b0c989da89df52a9c14826` |
| N64 boot B USB | `7d1e6bc5bb747ad9e489111f28b0990eba44412bd7aefa001a094fafe4d564f1` |
| Selected ares trace | `752949d445dc7cd9ca20a2a84d3b0bd90dfc138de5a064b0cc31843ba654becd` |
| Selected Mupen64Plus trace | `cfeccbcb913ff41d803be97846ed25d9ed073587726bd4dcac701413888f5796` |

The exact ROM, raw packets, signed intervals, optical captures
and padded and short-list calibration packets are archived by
ROM SHA-256.

## Single-row RSP DMA page seam

ROM SHA-256 `5bb895efe550600f6913e12b969f225044ae52b12dde85dd4e64a988bca02b94`,
source `c527cea`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 674-row batches had
246 exact matches, 143 timings in range, 262 observations, one expected
fault, the known EverDrive #139 difference and 21 planned skips. #1028
and #1031 matched in both batches and passed their targeted USB reruns.
The optical packets from boot A agreed with USB. The #24 timing
roundtrip gave 130 Count and #524 detected all four controllers.
[Fixture](rsp.md#single-row-dma-page-seam)

| 32-iteration geometry | N64 quiet BREAK, Count | Signed difference from preceding arm, Count |
| --- | ---: | ---: |
| NOP | 327–334 | — |
| 320 bytes in page | 1,867–1,874 | +1,533 to +1,547 |
| 320 bytes split 256 + 64 | 2,103–2,110 | +229 to +243 |

The ranges held at both page pairs and in both traversal orders.
The scored quiet split band is +172 to +300 Count. The identical
128 + 128 + 64 parcel sizes in both reads leave a positive
completion contrast. #1028's split after 160 bytes remains
an independent parcel-count control.

On separate one-read launches, the first DRAM read began at
+15 and +21 Count in the two earliest arms and returned 128
transferred bytes. The read beginning at +27 Count returned
256 for both geometries. At +39 it returned 256 or 320, and at
+51 it always returned 320. STATUS remained `044` at the first
four offsets. At the last offset it was `040` in-page and `040`
or `044` for the split. The later MEM_ADDR and second DRAM reads
saw all 320 bytes in each of these snapshots. Both LENs read
`00000FF8`. These are ordered MMIO observations, with individual
read brackets in the trace. The sample can span several cursor
updates and can widen the independently recorded BREAK bracket.

Selected ares v19 gave a quiet split contrast of −7 to +23 Count
and selected Mupen64Plus v25 gave −7 to +7. The signed deviations
from console were −250 to −206 and −250 to −222 Count, respectively.
Both scored `0x68`, including the missing intermediate cursor
witness and the quiet timing failures. The payload and ACK controls
still completed.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `4355e6fe226e051df765b3ebe440f63ecf864d20bc09a67d78cf09a3c0625f59` |
| N64 boot B USB | `d7575f04428028b3390811e9902071b2b798baadb3ac3af3ee3ce76633f34416` |
| Selected ares seam trace | `114462cc5701f78b6f3eb7084026e8abd0e6c1e28bcbbb4ea4b45385dd8a1fd4` |
| Selected Mupen64Plus seam trace | `e84eab23de6b00704e314a823b09eb4d59f0e8f9ce20ff7fedc6c8e684561adc` |

The exact ROM, raw cursor sequences, signed comparisons and
optical captures are archived by ROM SHA-256.

## DMA-idle RSP loop and straight-line pacing

ROM `8e1302915e4b75e82645115d3f7b9069409f8bb0f53c3610b3edb544d0f30095`
passed all 18 functional arms on each of two direct SummerCart64
NTSC cold boots with Expansion Pak and four neutral controllers.
All SIG, BREAK, checksum, terminal-PC and IRQ/ACK checks passed.
The matched bodies have three dynamic instructions per iteration.

| Body or paired contrast | N64 CP0 Count interval |
| --- | ---: |
| Taken loop, 128→256 slope | 2.914…3.070 per iteration |
| Straight-line, 128→256 slope | 2.148…2.305 per iteration |
| Unrolled fallthrough, 128→256 slope | 2.156…2.305 per iteration |
| Loop minus straight line at 256 | +185…+206 |
| Fallthrough minus straight line at 256 | −10…+10 |

This directly measures scaling without loop redirects, with
an untaken branch-decode control. #1025 provides the
independent operand and taken-branch ground truth. Selected
ares overlaps every signed timing band. Selected Mupen
delivers the event with effectively no resolved slope. No
experimental issue-clock overlay was used for these packets.

| Raw packet | SHA-256 |
| --- | --- |
| N64 A | `a1b5cbc7e4bf1945594247c14ac54e15ce15bc76d8798d97b27c5da102d19f0d` |
| N64 B | `f5ad7c06a0cf1d4c4832131458c54ee4df2db8013f9c25a68a6410427f716c0a` |
| ares | `badcd82bdcff51c749631b6ff899b1d66a5f8cc0e03003c80ba583770c39410e` |
| Mupen64Plus | `22ae2236d767135dc672e406221db397a6d1886af673b490a87a4e4dbd7af659` |

Both this fixture and the cached zero-fill phase comparison
use reference lock `f48b11ac…`. The ROM-indexed archives
retain the raw packets and exact component pins.

[Fixture and decoder](rsp.md#dma-idle-rsp-loop-and-straight-line-pacing)


## DMA-idle BREAK and branch loop length

ROM SHA-256 `86e40247770a0b304eda776c7985c4f9ebcdd5c95369ca39ba2cb472167b1509`,
source `21595b0`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Each 673-row cold batch had
245 exact matches, 143 timings in range, 262 observations, one expected
fault, the known EverDrive #139 difference and 21 planned skips. #1025,
#1029 and #1030 matched in both batches. Both targeted IDs also matched
on every USB rerun.
Boot A supplied the three verified screenshots. The timing roundtrip
showed #24 at 130 Count and #524 detected all four controllers.
[Fixture](rsp.md#dma-idle-break-and-branch-loop-length)

All 192 #1030 trials used VI line 192, DMA idle and the same cached
Cause.IP2 observer. They verified terminal PC and work, raw MI.SP
and its ACK, and the release offset. Both passes in each cold batch
and each targeted rerun reproduced the same brackets across all
eight offsets. The clear-to-set sample interval determines the
observed bracket width.

| RSP program | N64 Cause.IP2, Count | Signed change from preceding program, Count | Selected ares v19, Count | Selected Mupen64Plus v25, Count |
| --- | ---: | ---: | ---: | ---: |
| Immediate BREAK | 3–14 | — | 0–30 | 0–4 |
| 1,024 loop iterations | 9,997–10,006 | +9,983 to +10,003 | 9,989–10,022 | 1,997–2,006 |
| 2,048 loop iterations | 19,981–19,990 | +9,975 to +9,993 | 19,965–20,006 | 4,997–5,006 |

The guest uses absolute bands of 0–24, 9,985–10,018 and
19,969–20,002 Count, a ±20 Count phase contrast and a paired
9,970–10,016 Count length contrast. These allowances apply to this
loop and observer. The hardware bracket for immediate BREAK
includes release, instruction execution and propagation to CPU IP2.
The two loop increments overlap at the resolution of the sampler.

The selected ares result was `0xD0`. Its signed edge differences
from hardware, in table order, were −14 to +27, −17 to +25 and
−25 to +25 Count. The individual offsets retained different
brackets. Selected Mupen64Plus returned `0x90` with respective
signed differences of −14 to +1, −8,009 to −7,991 and −14,993 to
−14,975 Count. Its first Cause poll already saw immediate BREAK.
Both emulators completed the work and ACK controls. These
comparisons use the selected builds and the exact cartridge ROM.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `029692cc90453f802986a10b5a0bc884d77ad39b69ecabb658d8164fb8eb2fe1` |
| N64 boot B USB | `bad21411fb9543fa5f433cab8458e96470cfb08c0fb2858982d12aedbaff26ea` |
| Selected ares length trace | `531aae013b6a172807fda4493c93bf7d929a68c9bdde3a6f3d2ee8cf3c4d3dc0` |
| Selected Mupen64Plus length trace | `a9e360707690b3c5a91603ee495a25be513f631c4ebfdebd29f52c6ad0089ca6` |

The exact ROM, calibration source, raw packets and signed
comparisons are archived by ROM SHA-256.

## LoadBlock history before LoadTile

ROM SHA-256 `e7515ae28036d715af2a97ad3821a8bbeabd1f260cf2d4a08afed021035f2f81`,
source `ee08659`, ran on five NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Boots A, B and C matched
their targeted #1121, #1122 and #1123 rows. Boots D and E repeated the
#1122 match. Four full batches had only the known EverDrive #139
difference. Boot D also reported `0x22` on the unrelated SI #518
neutral-read row. Boot E repeated the #1122 result with #518 matching.
The optical report from boot A agreed with the 672-row USB report,
including #24 at 129 Count and the four detected controllers in #524.
[Fixture](rdp.md#loadblock-history-before-loadtile)

| Target arm | CURRENT at END, Count | First raw MI.DP, Count | Settled STATUS |
| --- | ---: | ---: | ---: |
| Equal-width NOP, ordinary | 93–139 | 2,408–2,431 | `080` |
| Other descending-S block | 75–121 | 2,420–2,443 | `080` |
| Increasing-S, same texel count | 76–121 | 2,436–2,459 | `080` |
| Swapped S endpoints | 112–158 | 2,442–2,465 | `080` |
| FullSync in the LoadTile slot | 93–139 | 203–226 | `080` |
| LoadTile retained, ordinary | 93–139 | Clear through 80 ms on all three boots | `0E0` |
| Equal-width NOP, bounded wrap | 125–170 | 2,440–2,463 | `080` |
| LoadTile retained, bounded wrap | 108–156 | Clear through 80 ms | `0E0` |

All arms retained SP_STATUS `001`, checked the accepted START and END,
and verified the ACK state and private source. #1123 restored
the low RDRAM bytes after both wrapped submissions.

Selected ares v19 and Mupen64Plus v25 both completed the prior list
and fetched through END in the exact #1122 ROM. Both raised a raw
DP event on the target and settled at `080`, scoring `0x06`. Their
raw DP brackets were 0–64 and 0–39 Count respectively. The console
supplies a lower bound on the suppressed DP edge, so the comparison
retains the actual brackets and stall duration.

Standalone reductions using separately authored buffers reproduced the
stall with a changed source address, a source shifted by two bytes,
and without the earlier short texture upload. A separate exact-ROM
holdout kept SL=2507, TL=900 and DXT=852 fixed. SH=458 and 459
yielded 2,048 and 2,049 signed texels. Each completed on two cold
boots, with raw DP at 2,428–2,467 and 2,441–2,467 Count,
respectively. SH=1739 still stalled through 80 ms on that ROM.
These results bound the tested coordinates and texture state.
The holdout ROM SHA-256 is
`49c41fde5ad8b3f73dfcf02ea50b81a48f82702c3c9b9b2490982a2baccbe3b5`.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A | `a9cc17fdcbf1219bc2ee0c6a0afa4ac46f1ed229cedb9b241580536eb5cdabe8` |
| N64 boot B | `3ce7af93e8eec54b07dbb60233d8ae35e10542da476e4b0969b58ebe816e05ff` |
| N64 boot C | `84fd3739c54b1f35d959d8538bb4e1d20486501f00fc6ccb796d4961fba49dfe` |
| N64 boot D | `51993018c5edaaf50e47422488c33553b813ebc9cf067539fc2ba03309b0e71a` |
| N64 boot E | `c7342723e4b3e369d7806d508fb72b4990446511daddf2b29621ca26d5cbd092` |
| Selected ares #1122 | `29801bd8fe1b1d6bcd6492505df2e6bb52a736857af0c5c5a3444cbb775c1065` |
| Selected Mupen64Plus #1122 | `f0c263a2bdb6fdc4853144250c5daed36ac03c899b97afe178aefab7023c50d3` |

The exact ROM, USB packets, optical captures and capture verifier
are archived by ROM SHA-256.

### Signed LoadBlock span holdout

IDs 1148–1150 ran on independent cold NTSC N64 boots on the same ROM
`49e7176cb19361eeb6d7f5f0bcf6727aeea84adfb208e945d0777a6060aa9d37`. Each boot used the
pinned libdragon SDK `e356bf3f56f7`, an Expansion Pak, EverDrive-64 X7
and four neutral controllers. The automatic batch skipped each manual
arm. USB selected one arm per boot, and the runner powered off before
the next arm. All three targeted selections matched.
[Fixture](rdp.md#loadblock-history-before-loadtile)

The same authored RGBA16 texture used image width one and source
`415F80`. A separately acknowledged prime established the
image state. The target inherited it without a texture-image reissue.
All three targets used the 392-byte range `41F000–41F188`,
tile 3, SL 2507, TL 900, DXT 852, the same tile-4 LoadTile and terminal
FullSync. Only SH differed. Each arm checked the private source after
the measurement. Times below are CP0 Count from the END offer.

| ID | SH | Signed texels | CURRENT at END | Raw MI.DP | Settled STATUS |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1148 | 459 | 2,049 | +93 to +139 | +2,453 to +2,476 | `080` |
| 1149 | 1099 | 2,689 | +94 to +139 | Clear through +3,750,007 | `0E0` |
| 1150 | 1739 | 3,329 | +93 to +139 | Clear through +3,750,006 | `0E0` |

A standalone cold midpoint probe first observed `031488/0E0` in
CURRENT/STATUS, with CURRENT reaching END at +99 to +143 Count and
no raw MI.DP through 80 ms. Its source was `021F80` with the same page
offset. The prior standalone boundary boots also completed the
2,049-texel arm. These observations establish the three tested
outcomes for this authored history.

The 802-row cold batches each contained 276 observations,
145 in-range timings, one expected exception,
the known EverDrive #139 difference and 60 planned skips.
The cold batch for #1148 also had a #1137 first-extension outlier.
The #1137 retry read CURRENT/STATUS `270118/170` after
the first sample read `270028/1A8`.
The other pre-existing row outcomes matched the preceding ROM.
All eight diagnostic build modes compiled. The host suite ran 75 tests
with three skips and no failures. Console qualification used raw USB.

| Capture | SHA-256 |
| --- | --- |
| Standalone midpoint cold USB | `2cf88b20f0def705fcc7e86a2d130cdff553f1bebcc099bd5e2059b2d314852f` |
| Targeted #1148 cold USB | `0cc51f21bc20bcf5214b6fa5f3e0d92397da653b6eae22bc5ac178ab7eef0a33` |
| Targeted #1149 cold USB | `80a72d5a16421ddcb4920390e4dfc4a2f051ff74565bc2da9a9078783ba1f1c1` |
| Targeted #1150 cold USB | `1e02f46eab016b184b1278fc6b2d0faf69b38209a35a68b64c35ab64af38a374` |

The exact ROMs, source, raw captures and verifier are archived under
`Accu64Validation/runs/c01ab7b9e68f6be608521a4c9dd23ce89a22343bed88d2c65cbf7f9b2a64e122/`
and `Accu64Validation/runs/49e7176cb19361eeb6d7f5f0bcf6727aeea84adfb208e945d0777a6060aa9d37/`.

## DMA-idle RSP release phase

ROM SHA-256 `3f4633a348020f8d49606a314d78f1cca924047ce2e03c15cca9b0008cc91d73`, source `8d2f8d4`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Both 669-row batches had 244 exact
matches, 143 timings in range, 262 observations, one expected fault,
the known EverDrive #139 difference and 18 planned skips. #1025 and
#1029 matched in both cold batches and in their targeted reruns.
Boot A supplied the screenshots. The optical and USB packets agreed
on generations 1, 1 and 2. USB #24 measured 129 Count and #524 detected
all four controllers.

All 512 #1029 trials verified the same terminal PC `56C`, checksum
`00002800`, no DMA during the sampled states and a single SP ACK
clearing both MI.SP and Cause.IP2. On every observer arm the
pre-release timestamp was the requested 0, 2, 4, 8, 16, 24, 32 or
48 Count plus 1–2 Count relative to the assembly anchor. The
release write brackets were 1–2 Count wide. The two branch bodies
and both traversal orders reproduced the same Cause.IP2 bounds.
[Fixture](rsp.md#dma-idle-branch-release-phase)

| CPU observer | First poll, Count | Last clear poll, Count | First observed completion, Count |
| --- | ---: | ---: | ---: |
| Cached Cause.IP2 | 3–4 | 19,981–19,982 | 19,989–19,990 |
| SP_STATUS at 19,936 | 19,938–19,952 | 19,938–19,952 | 20,038–20,052 |
| SP_STATUS at 19,984 | 19,988–20,000 | — | 19,988–20,000 |
| SP_STATUS at 20,000 | 20,003–20,015 | — | 20,003–20,015 |

The first three columns of timing are relative to the pre-write
release timestamp. The Cause edge lies inside 19,981–19,990 Count.
All eight release offsets gave a signed bracket of −9 to +9 Count
against offset zero. That is the observed bracket resolution. The
new case allows an absolute 19,960–20,004 Count Cause bracket and
a ±20 Count phase contrast. #1025 keeps its prior bands.

The near first status sample found HALT in all 128 console
trials. Selected ares v19 found it in 18 of 32, and its last
near-arm terminal sample ended at +20,098 Count. Its cached
Cause brackets spanned 19,965–20,006 Count, with signed differences
by phase contained in −25 to +25 Count against hardware. The
guest scored `0x70` while its #1025 row matched in the same batch.
Selected Mupen64Plus v25 bracketed IP2 at 4,997–5,006 Count in all
phases and saw HALT on the first early poll. It scored `0x30`.
Its signed Cause difference from hardware was −14,993 to −14,975
Count. Both engines passed the work and ACK checks. The raw SP_STATUS
sampling and cached CPU edge witnesses are retained together.

The earlier isolated #1025 ares experiment ran the same BNE workloads
under three RSP DMA builds and holds active RSP execution separate
from the guest's status polls. Its original source-attested receipt
is retained alongside this independent release-phase test.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `95805ce86b86141e4cf38c46fb66b88225d86a5098e2124b80a2cdd4f556f3d6` |
| N64 boot B USB | `590db090fae71a0237959f81580c0e79780f5e6fe2968d3b525bc5784419ea4d` |
| Selected ares phase trace | `40a5b8728536e077ed8de0e11749cbb6aa609ab2e3f231dd8fb909662d034833` |
| Selected Mupen64Plus phase trace | `1cfaff3588556c9772ec682c2779eb2359652abf511ca8d1de5766fe8330151e` |

The exact ROM, packets, signed comparisons and capture verifier
are archived by ROM SHA-256.

## Forward and reversed-S multi-row LoadTLUT

ROM SHA-256 `b8004a0f15433d3b66b09e83ea300e9521abf74883ab3f6e4f9350493f22c59b`, source `04c7108`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers. Both 668-row batches had 243 exact matches,
143 timings in range, 262 observations, one expected fault, the known
EverDrive #139 difference and 18 planned skips. Each boot then ran
#1120 and #1119 over USB. Both cases matched on both boots. Boot A
supplied the screenshots. Their optical packets matched USB generations
1, 1 and 2. USB #24 measured 130 Count and #524 detected all four pads.

Each prior-list and one-row control fetched through END and posted a
fresh raw MI.DP that the CPU acknowledged. In #1119 the forward
multi-row load also fetched through END. Both the early 1 ms and
settled 80 ms samples retained `STATUS 0F0`, `SP_STATUS 001`, and raw
MI.DP clear. In #1120 the reversed-S load fetched through END, posted
MI.DP and drained to `STATUS 080`. The two TMEM readbacks matched all
2,048 expected tags and both framebuffer guards on both boots. Their
hash was `AC6E35C5`. The after-load readback also provided a fresh
START, END and FullSync. [Fixture](rdp.md#multi-row-loadtlut-and-fullsync)

| ID and range | CURRENT reaches END, Count | First raw MI.DP, Count | Settled STATUS |
| --- | ---: | ---: | ---: |
| #1119 prior list | 0–141 | 0–175 | `080` |
| #1119 one row | 12–166 | 158–203 | `080` |
| #1119 forward multi-row | 13–101 | Clear through 3,750,000 | `0F0` |
| #1120 prior list | 0–121 | 0–176 | `080` |
| #1120 one row | 0–59 | 151–184 | `080` |
| #1120 TMEM seed and readback | 37–155 | 3,207–3,264 | `080` |
| #1120 reversed S | 0–59 | 392–424 | `080` |
| #1120 final readback | 0–50 | 1,556–1,612 | `080` |

The forward settled snapshots span 3,750,017–3,750,187 Count.
The checks score fetch completion, raw MI, status, SP halt, ACK
and data. The Count brackets are telemetry.

Selected ares v19 passed the prior list, one row and initial readback.
It reached END and raised DP at +0–61 Count in the forward arm,
with settled `STATUS 0A0` and result `0x06`. The reversed arm
also reached END and raised DP, at +0–64 Count. It retained status
`0A0` and scored `0x04`, stopping before the final readback.

Selected Mupen64Plus v25 also reached END and raised DP in #1119,
at +0–39 Count with STATUS `080` and result `0x06`. In #1120 it passed
the seed, reached END and raised DP at +0–39 in the reversed arm.
On the following range CURRENT stayed at START, STATUS held `0A8`
and MI.DP stayed clear through 10 ms. The result was `0x07`.
Across the two selected engines, the reversed arm delivered raw DP
328–424 Count earlier than the N64 under these polling brackets.
The archived signed comparisons preserve the per-engine intervals.

The earlier independent sweep B pinned the same forward suppression
with a different list layout. The separately source-attested trial
receipts cover six synthetic sweep-B rows and 17 protected palette
rows. The Mupen trial additionally retained the 68-row DPC packet and
nine captured graphics controls. Those results qualify the scope of
the experimental renderer changes on their original fixtures.
The captured Y79 LoadTile strip is a separate investigation.

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `a6d3759d6d0032fea94fbd95ad6a31b905961b20ff6a059be1878d17d2dfd69e` |
| N64 boot B USB | `36c7d09e65e5a0577a37fae56f7d2e61a2710de797d8aa412bd8bf558bba1541` |
| Selected ares #1119 trace | `2192711fccbc8b6ac59e66478537d2c19409ae85a14e6932e6bdfea80e7e363c` |
| Selected ares #1120 trace | `9925e17251edb0aef144c2d0cfb6f9ccd63d5d051983c779c6a60226f6fcdc30` |
| Selected Mupen64Plus #1119 trace | `1c7ae8f26fbc98a2b04def7dee3f2c143bb487aab0b73d15d30e8a877a127c92` |
| Selected Mupen64Plus #1120 trace | `cd68096124c5add9714dc9dd679b2cb7085c2437ddbeb831c644345089140424` |

The exact ROM, console records, trace verifier and native captures
are archived by ROM SHA-256.

## Single-row RSP DMA page splits

ROM SHA-256 `3d5779104e0c7b2d1af3f856d1bd72e9ba9d85f54a1bcbb06fda19f520f784e0`, source `81f227c`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Both 666-row batches had 243 exact
matches, 143 timings in range, 262 observations, one expected fault,
the known EverDrive #139 difference and 16 planned skips. #1027
and #1028 passed during the batches and both targeted USB reruns.
Boot A supplied the tracked screenshots. The USB and optical
packets agreed on generations 1, 1 and 2. The #24 and #524 USB
round trips measured 129 Count and detected four controllers.

All 224 #1028 trials verified the payload, guards and common BREAK
path. Every read reached its exact terminal source and local cursor
with both LEN reads at `00000FF8`. In each trial MI.SP and CPU IP2
set at BREAK and cleared on one ACK. All trials used VI line 192
with H_VIDEO zero, AI_LEN zero and no DPC range outstanding. Within
each 8 KiB arena, the two pairs sample boundaries 4 KiB apart.
The synthetic source starts were `382100`/`382160` (within page)
and `382700`/`382760` (crossing), then those four addresses plus
`1000`. [Fixture](rsp.md#single-row-dma-page-splits)

| Arm | One iteration | 32 iterations | 32 minus NOP | 32 minus same alignment |
| --- | ---: | ---: | ---: | ---: |
| NOP | 23–30 | 327–334 | — | — |
| 16 bytes | 43–50 | 811–818 | +477 to +491 | — |
| 64 bytes | 47–54 | 955–962 | +621 to +635 | — |
| 320 bytes within page, aligned | 75–82 | 1,867–1,874 | +1,533 to +1,547 | — |
| 320 bytes within page, low bits `60` | 75–82 | 1,867–1,874 | +1,533 to +1,547 | — |
| 320 bytes split at 256 | 79–86 | 2,103–2,110 | +1,769 to +1,783 | +229 to +243 |
| 320 bytes split at 160 | 87–94 | 2,295–2,302 | +1,961 to +1,975 | +421 to +435 |

The ranges are the extrema of Count brackets across both cold
batches and both reruns. The one-iteration split contrasts were
−3 to +11 and +5 to +19 Count. The scored build allows ±12 Count
around the one-iteration absolute midpoints and ±64 around the
32-iteration absolute and split midpoints. The latter within-page
alignment comparison permits ±24 Count. Both validation boots fit
the same raw extrema measured on the initial calibration ROM.

Selected Mupen64Plus v25 and ares v19 passed all 56 payload,
cursor, BREAK and ACK checks each. Mupen64Plus gave 3–10 Count
for all arms and scored `0x60`. Ares scored `0xE0`. Its 32-read
within-page alignment bracket varied between passes, and it gave
−31 to +31 and −7 to +27 Count for the 256 and 160 split contrasts.
The table retains native minus N64 for 32 iterations.

| Arm | Mupen64Plus v25 minus N64 | ares v19 minus N64 |
| --- | ---: | ---: |
| NOP | −331 to −317 | −7 to +15 |
| 16 bytes | −815 to −801 | −471 to −437 |
| 64 bytes | −959 to −945 | −471 to −441 |
| 320 bytes within page, aligned | −1,871 to −1,857 | −523 to −481 |
| 320 bytes within page, low bits `60` | −1,871 to −1,857 | −523 to −493 |
| 320 bytes split at 256 | −2,107 to −2,093 | −755 to −721 |
| 320 bytes split at 160 | −2,299 to −2,285 | −943 to −917 |

| Source | Raw SHA-256 |
| --- | --- |
| N64 boot A USB | `eaf743645521f3b201b83fa25a3c71e1ab5e00d9f612bb8041403bf92e0496e4` |
| N64 boot B USB | `1bb1e8ffd9a59cc9c9a7e0c63ff687f97b97b022269c0511bf52f3dc8d530ccb` |
| Selected Mupen64Plus trace | `c7c1a2646788557a1cfd007aa5bbb143aea8bb73b411ee67e7959b03bfb3fa79` |
| Selected ares trace | `4495b6fccbe2c15104c229cdbdc786f98a9c35061ce9215fea7b9a1d5fc4128d` |

The exact ROM, console and native receipts, signed intervals and
trace verifiers are archived by ROM SHA-256.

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
[Fixture](cpu.md#vi-current-publication-holdout)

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

### Wrapped DP cross-reference

The #309 cold and targeted runs captured raw old DP, its ACK,
the wrapped fetch cursor and a fresh DP with SP halted at PC
`770` and STATUS `043`. The FullSync arms asserted raw MI.DP at
119–190 Count from unfreeze with START+END and 147–170
with START only. The START-only arm held `000380/000340/000140/540`
through the raw IRQ, ACK and terminal sample. The matched NOP
reported no raw DP in the observation window.
[Existing case](rdp.md#queued-start-and-end-behind-a-wrapped-range)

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

## Ordinary RSP DMA prefix

ROM SHA-256 `5392544b05fca884fbca873e0598ff080e53be674a76352293b6746f2625ab67`, source `ff38a2b`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Both 664-row batches had 241 exact matches,
143 timings in range, 262 observations, one expected fault,
the known EverDrive #139 difference and 16 planned skips.
IDs 1024 and 1027 also matched during both targeted USB runs. Boot A supplied
the screenshots. The optical packets agreed with USB generations
1, 1 and 2. USB #24 measured 130 Count and #524 reported four ports.

All 80 trials returned the expected descriptor pointer, payload and
guards. The CPU entered with MI mask 1 and Cause.IP2 clear, observed
IP2 at BREAK, and cleared it and MI.SP with one ACK. All DMA arms
drained with MEM_ADDR `0xC80`, DRAM_ADDR at source + 6,128, and
both LENs at `0x01000FF8`. The no-DMA arm retained separate cursor
observations. [Fixture](rsp.md#ordinary-dma-prefix-to-break)

Count brackets start before the release write. Signed deltas compare
each arm to its paired no-DMA trial. Admission counts are asserted
BUSY samples in the serial arms and asserted FULL samples in the
mixed FIFO arm. Final drain counts are asserted BUSY samples.

| Arm | Release to IP2 | Paired delta | Admission wait samples | Final BUSY samples | FULL after second offers |
| --- | ---: | ---: | ---: | ---: | ---: |
| No DMA | 595–602 | — | 0 | 0 | 0 |
| Read only | 2,339–2,346 | +1,737 to +1,751 | 356 | 8 | 0 |
| Write only | 2,027–2,034 | +1,425 to +1,439 | 280 | 6 | 0 |
| Mixed BUSY | 2,167–2,174 | +1,565 to +1,579 | 312 | 6 | 0 |
| Mixed FULL | 1,699–1,706 | +1,097 to +1,111 | 198 | 12 | 24 |

The paired mixed FULL minus mixed BUSY interval was -475 to -461 Count.
Each arm uses a private synthetic descriptor schedule. The CPU brackets
measure the whole standalone prefix, including scalar issue, DMA
service and delivery of the raw interrupt line.

The selected emulator replays used the same ROM and four neutral
ports. Signed differences subtract the N64 bracket from each native
arm's bounds. Zero in a wait column means the guest never saw an
asserted sample at that program point.

| Engine | Arm | Release to IP2 | Native minus N64 | Admission wait samples | Final BUSY samples | FULL after second offers |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| ares | No DMA | 583–610 | -19 to +15 | 0 | 0 | 0 |
| ares | Read only | 783–818 | -1,563 to -1,521 | 24 | 0 | 0 |
| ares | Write only | 783–810 | -1,251 to -1,217 | 24 | 0 | 0 |
| ares | Mixed BUSY | 787–810 | -1,387 to -1,357 | 24 | 0 | 0 |
| ares | Mixed FULL | 679–710 | -1,027 to -989 | 0 | 0 | 0 |
| Mupen64Plus | No DMA | 3–10 | -599 to -585 | 0 | 0 | 0 |
| Mupen64Plus | Read only | 3–10 | -2,343 to -2,329 | 0 | 0 | 0 |
| Mupen64Plus | Write only | 3–10 | -2,031 to -2,017 | 0 | 0 | 0 |
| Mupen64Plus | Mixed BUSY | 3–10 | -2,171 to -2,157 | 0 | 0 | 0 |
| Mupen64Plus | Mixed FULL | 3–10 | -1,703 to -1,689 | 0 | 0 | 0 |

Both native runs passed the payload, cursor and drain checks.
Their `0x20` result identifies the missing FIFO witness.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 boot A USB | `dddb849f5f220b79fc5964617753e3b3e2e790390d1e9c872a93558428df5bdc` |
| N64 boot B USB | `2c0599d0f4a987efbdfd0657b612a6a2923481a7ae39f45c97a0a7ccfac41344` |
| ares RAM | `77f76d922dc54afe976a6bab44a240d1f48b14ed314d7a5e0233f0346ba6f6f2` |
| Mupen64Plus RAM | `09d53f4864cb9e4dcdae57af28b7177e731955fca0760d62dad2d38c95cda3b0` |

The initial integrated ROM `1bf68f384044d093e9379d3fe6f2e9fb6fe4d2a0d15c5a643115b21d2446b466`
passed #1027, and its layout shifted #1024 progress outside the
previous window on both console boots. The qualified build copies
the poll masks and checkpoints to the local polling frame before
the loop. #1024 passed with its existing windows.

The exact ROMs, raw traces, signed comparisons and verifiers are archived by ROM SHA-256.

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
except raw CURRENT, which is decimal. [Fixture](cpu.md#vi-short-restart)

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

## Multi-port SI burst timeline

ROM SHA-256 `9dcf335b0ab8cb9a8ca58f5d3b92f437dd0a10c6e9fab6048489b761f442a013`, source `15b8a93`,
ran on two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7
and four neutral controllers. Each 662-row boot had 239 exact matches,
143 in-range timings, 262 observations, one expected fault,
the known EverDrive #139 difference and 16 planned skips.
IDs 552–558 matched in both cold batches and in targeted USB runs.
Boot A supplied the tracked screenshots. Their optical packets were
verified against USB generations 1, 1 and 2. USB #24 measured 129 Count
and #524 reported all four ports.

The four-pad runs detected mask `F` in every arm. The commanded masks
were `0/1/3/7/F/1/F` in test order. The final READ replies were neutral,
the reset replies carried the standard controller ID, and
168 of 168 trials witnessed the ordered first-new/last-old split.
Both endpoint and full-scan traces retain Count brackets, sampled
BUSY and READ_PENDING, and the cursor and raw MI.SI through ACK.
[Fixture](si.md#si-read-burst-timeline)


With two pads connected, #554 also matched and recorded
a first-to-IRQ endpoint bracket of 1,068–1,480 Count. #555,
#556 and #558 skipped for insufficient ports.

With three pads connected, #555 matched and recorded a
first-to-IRQ endpoint bracket of 1,077–1,625 Count. The four-port
cases skipped for insufficient ports.

The endpoint-observer bounds below combine the two four-pad boots and
targeted runs. Times are CP0 Count from RD64B, with signed differences
formed within each trial. The full-scan observer and individual
samples are retained in the archive.

| ID | Command | First data | Last data | Raw MI.SI | First data to IRQ | Last data to IRQ |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| #552 | No wire | 29,657–29,977 | 30,961–31,483 | 30,859–31,365 | +1,070 to +1,648 | -547 to +344 |
| #553 | READ 1 | 41,817–42,148 | 42,920–43,726 | 42,979–43,554 | +1,052 to +1,623 | -555 to +347 |
| #554 | READ 2 | 53,957–54,262 | 55,264–55,835 | 55,315–55,728 | +1,079 to +1,659 | -520 to +344 |
| #555 | READ 3 | 66,061–66,417 | 67,389–67,973 | 67,218–67,869 | +1,044 to +1,627 | -572 to +320 |
| #556 | READ 4 | 78,251–78,575 | 79,558–80,130 | 79,411–80,023 | +1,069 to +1,636 | -573 to +347 |
| #557 | Reset 1 | 40,940–41,301 | 42,272–42,814 | 42,101–42,645 | +1,046 to +1,459 | -533 to +279 |
| #558 | Reset 4 | 74,778–75,094 | 76,079–76,701 | 76,130–76,596 | +1,055 to +1,645 | -516 to +344 |

Each added READ moved first publication later by
+11,799 to +12,514 Count and raw MI.SI by
+11,490 to +12,805 Count. These are conservative
differences between endpoint bracket ranges. The first-to-IRQ ranges overlap
for all seven cases. Last-data and IRQ brackets overlap, which limits the
ordering claim at the final burst. The observers measure the CPU-visible
budget from RD64B and do not timestamp the Joybus wire edges.

The selected emulator replays used the same ROM and four neutral ports.
Both the guest results and the two observer modes are preserved. The
signed differences below use full-scan brackets, which continue sampling MI
before first publication. Negative values are earlier than hardware.

| Engine | ID | First data minus N64 | Last data minus N64 | Raw IRQ minus N64 |
| --- | --- | ---: | ---: | ---: |
| ares | #552 | -786 to +488 | -2,250 to -925 | -2,371 to -850 |
| ares | #553 | -922 to +816 | -1,873 to -337 | -1,896 to -180 |
| ares | #554 | -135 to +912 | -1,380 to -404 | -1,441 to -357 |
| ares | #555 | +279 to +1,478 | -1,175 to -96 | -1,057 to +143 |
| ares | #556 | +733 to +1,810 | -764 to +395 | -690 to +387 |
| ares | #557 | -906 to +398 | -2,016 to -1,059 | -2,045 to -1,022 |
| ares | #558 | -765 to +453 | -2,122 to -820 | -2,009 to -826 |
| Mupen64Plus | #552 | -538 to +530 | -2,021 to -637 | -2,110 to -711 |
| Mupen64Plus | #553 | -589 to +964 | -1,554 to +46 | -2,119 to -423 |
| Mupen64Plus | #554 | +158 to +1,240 | -1,192 to -73 | -1,348 to -233 |
| Mupen64Plus | #555 | +532 to +1,619 | -963 to +69 | -847 to +276 |
| Mupen64Plus | #556 | +904 to +1,857 | -411 to +549 | -433 to +688 |
| Mupen64Plus | #557 | -39,441 to -38,102 | -40,558 to -39,700 | -40,589 to -39,698 |
| Mupen64Plus | #558 | -73,284 to -71,976 | -74,620 to -73,451 | -74,565 to -73,534 |

ares returned `0xC0` for each burst case. The guest did not observe an ordered split or a busy intermediate cursor.

Mupen64Plus returned `0xC0` for each burst case. The guest did not observe an ordered split or a busy intermediate cursor.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 four-a USB | `605d3170829f3a5d1596e7fb95bff3a13699f9f0b8919c241f6cb48740fcc083` |
| N64 four-b USB | `7d4dedae287fe12d6fd049f5bd72b34d6a8f17a18f26bd719e9b3f38c7beb9d4` |
| N64 two USB | `07e0e5055a65cf66f42a23832a96a36022a331d70992acba41a16f47cd6477c7` |
| N64 three USB | `1c12391f49c7633fcd468c9493b9f185581ef2add9c06b4cf4f8b346b4c028f4` |
| ares RAM | `2c153ff25185b4cb8536752acb819cf7e1a265e139cee91b5842aff5a05742e7` |
| mupen RAM | `194d20967ffcd71df4ad9396fa623750155a4d1dd48a670b72b8f828540dab5a` |

The exact ROM, raw packets, timing brackets and verifiers are archived by ROM SHA-256.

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
[Fixture](cpu.md#vi-setup-and-beam-witness)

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

## SI read burst timeline

ROM SHA-256 `b85d48f5d49cadfcda4be4881769067b7d46d98f9d6886af83340d9d718065d8`, source `ac9b1df`
ran on two NTSC cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers. Both 656-row startup batches completed
with 233 exact matches, 143 timings in range, 262 observations, one
expected fault, the known EverDrive #139 difference and 16 planned
skips. Both targeted #552/#553 USB runs matched. The first boot
supplied the tracked screenshots. Their optical packets matched USB
generations 1, 1 and 2. USB #24 measured 129 Count and #524 reported
all four controller ports.

In 64 of 64 trials, including startup and targeted runs,
the CPU read burst 0 as new before reading burst 7 still at its
sentinel. With either command the cursor observations spanned
every eight-byte offset from +0 to +56 across repeats. Intermediate
offsets were visible with DMA_BUSY set and MI.SI clear. READ_PENDING
stayed clear in the sampled intervals. The endpoints sampled after
MI.SI matched the completed payload. Drain and ACK kept the terminal
cursor at +56. [Fixture](si.md#si-read-burst-timeline)

The brackets give signed CP0 Count differences from the source
observation to the destination observation. They include the guest's
uncached reads and MMIO. The last data and IRQ brackets overlap, so
the observed split after the first burst provides the stronger
ordering witness.

| Test | Observer | First change to last change | First change to MI.SI | Last change to MI.SI |
| --- | --- | ---: | ---: | ---: |
| #552 | Endpoints | +1,070 to +1,742 | +1,068 to +1,682 | -548 to +391 |
| #552 | Full scan | +664 to +1,849 | +626 to +1,855 | -774 to +550 |
| #553 | Endpoints | +1,020 to +1,719 | +1,063 to +1,628 | -565 to +347 |
| #553 | Full scan | +327 to +2,028 | +396 to +1,944 | -898 to +734 |

Both locked emulator builds ran the same ROM with four neutral ports.
Each #552/#553 result was `0xC0` across eight trials, for the absent
ordered split and intermediate cursor. The sampled cursor moved
from +0 to +56. Their first post-IRQ endpoint reads returned the
completed payload. The full sweeps also retained old data samples
taken before the first MI.SI read. The separate post-IRQ reads order
the two endpoints relative to that observation. #545/#546 returned
`0x2000` on both locked builds.

| Source | Raw trace SHA-256 |
| --- | --- |
| N64 boot A USB | `091b974a161575bdb15306d730886363e93036f49015a05b21e8beca9d7a328f` |
| N64 boot B USB | `0c14111ccab76df16bed2c2a848762bebefe343887c51a4068ede0547c479254` |
| Locked ares RAM | `fb6e1a2576e939adc8f0307d9a5cbebf5810ee95a63dc18de66fd3bb01995a3d` |
| Locked mupen RAM | `418d2edb90e658fb7b63eab14d0e9f3d3ecb187a26efacf91458abdecebc9aa3` |

The exact ROM, USB wires and emulator packets are archived by ROM SHA-256.


## COPY16 opcode 0D decoder controls

Five independent NTSC cold boots used an Expansion Pak, EverDrive-64 X7
and four neutral controllers. ROM SHA-256 `99aef4f5ff3144ee05d84ed32bc039a1e4e36e754c467828419b90e95b5b2870`, source `b31e80e`.
The 654-row startup batches reported 231 exact matches, 143 timings in
range, 262 observations, one expected fault, the known EverDrive #139
difference and 16 planned skips. Each boot then matched its manually
selected test. The first boot also supplied the tracked screenshots.
The optical packets matched USB generations 1, 1 and 2. USB #24
measured 130 Count and #524 reported all four controllers.

#1110 and all four decoder controls returned the same tag indices
at 100 ms and one second. In output order these were
`1730, 1731, 1728, 1621, 1832, 1833, 1834, 1727`. With odd-row LoadTile packing, the
corresponding TMEM halfwords were `6C2, 6C3, 6C0, 655, 72A, 72B, 728, 6BD`.
Every arm reached END, held STATUS `0E0`, kept MI.DP clear and
preserved the second row, the guard and the trailing marker.

#1115 retained the full tagged LoadTile. Its readback buffer and
guards stayed at prefill after the rectangle was replaced by NOPs.
#1116 and #1117 drew different pixels in their private textured
targets, with matching primer and replay outputs and intact guards.
Their first witness words were `AD6BA529` and `53174AD5`,
respectively. #1118 changed all four Z payload words with Z compare
and update clear. All load-and-readback arms checked 2,048 tags.
The raw row and bank observations are separate from the setup and
stall score. The original #1110/#1111 qualification pins remain
in the earlier [tagged holdout](#tagged-tmem-copy16-holdout).
[Fixture](rdp.md#copy16-opcode-0d-decoder-controls)

On the same ROM, selected Mupen v25 ran each new arm through the
ordinary controller menu. Both earlier textured draws matched the
N64 word for word. All four Mupen steeps returned short-upload
indices `3, 2, 1, 0, 3, 2, 1, 0` and matched the stall checks.
The hardware address source remains open.

| ID | N64 USB wire SHA-256 | Mupen RAM packet SHA-256 |
| ---: | --- | --- |
| 1110 | `d89f8764473462233da107a05045ec4a90ee4df0cfc7b9cd6f98ac9d58a351f6` | — |
| 1115 | `0c746d43897a12d5e4af89d635619c1e1eec5f8f8770cc3a92cf63269218a2b1` | `322c5e976bf6f0bf1fd909db2a91cde1405378dd50fe11319431c8d51774f0dd` |
| 1116 | `04eb1e6a0fa1460a5b7cbd8f1f89b558c9e0ef947aeff82f13faf2422808d968` | `a74588fb1d63e2ab6f46170ef503a8b6dfe3822989cd5a4fd0bc5bf770ded9a1` |
| 1117 | `429667eb8c0eeaad15fc44ab7ea8972291b3bcb85e76e02011a1b1d77a0b4fab` | `084c1559346fd7d5be3202c6f1a512cbf42b6ace881171a47baaab154bf25125` |
| 1118 | `778c1bfc7943f1cdae0f9cfc195ea7fe942209a2b377d6e21b2369f9baf189a1` | `b11d48f737757e963dbbdbd506c4b62f1ad0c491a717e44d6b7497f3ff1f87a9` |

The exact ROM, raw wires and emulator receipts are archived by ROM SHA-256.


## RGBA32 COPY triangle coverage

ROM SHA-256 `834cb0f546968644e7a795636fe4a736848599c461104656f32d6d10cd35c498`
from source `e102839` ran on two independent NTSC N64 cold boots with
Expansion Pak, EverDrive-64 X7 and four neutral controllers. The 650-row
boot batches had 231 exact matches, 143 timings in range, 262 observations,
one expected fault, the usual EverDrive #139 difference and 12 deliberate
skips. Both boots matched targeted #1113 and #1114. The first boot also
supplied the refreshed screenshots. Its optical packets matched USB
generations 1, 1 and 2. The #24 and #524 USB round trips measured 129 Count
and reported all four controllers, respectively.

The two COPY submissions differ only in the scissor top. At 2 pixels
both triangle rows are clipped. At 0 pixels the same steep opcode 0F
triangle writes into the RGBA32 target. A separate covered-scissor
control changes just the cycle type. All three arms use the same
RGBA16 LoadBlock with TLUT disabled and zero low SetOtherModes bits. The prefix FullSync
raised raw MI.DP and its ACK cleared it before each timed range.

| Arm | CURRENT reaches END, Count | First fresh MI.DP, Count | Final STATUS | Following marker | Changed words by row |
| --- | ---: | ---: | --- | --- | --- |
| Same triangle, one cycle | 83–226 | 4,875–4,901 | `080` | `A57132FF` | 0, 0 |
| COPY, both rows clipped | 152–201 | 277–304 | `080` | `A57132FF` | 0, 0 |
| COPY, covered | 153–201 | Absent through one second | `0E0` | Prefill | 32, 2 |

Both covered samples retained the same output at 100 ms and one second,
with both guards and the last two framebuffer rows untouched. The
fetch cursor reached END in every arm. The Count brackets are telemetry.

In the earlier straight-edge calibration, covered COPY changed eight
framebuffer words, painted the later marker and raised MI.DP at
274–300 Count. That separate control establishes that some covered
RGBA32 COPY triangles complete on hardware. Its ROM SHA-256 is
`2759d9a61321ba8abcf948b02e4e70412012dc54883d198c8a1366d3816475bd`.
[Fixture](rdp.md#rgba32-copy-triangle-coverage)

| Cold boot | Raw USB wire SHA-256 |
| --- | --- |
| A | `7edfe10eb80151445a13bcc77981459fb8436efd45d862f1b8289d95199996d7` |
| B | `facc03416609c117e3832611997ffd1185f375b38cfd4f3529fb9bbb0547361a` |

On the exact ROM, the selected ares v17 build ran both tests through
the ordinary controller menu in separate runs. It emitted the COPY32 hazard
for both COPY arms. Both reached END, painted the following marker and
raised MI.DP with STATUS `0E0`. The clipped arm still left the
framebuffer untouched and returned `0x800` for the status mismatch.
Its DP bracket was 367–401 Count, +63 to +124 Count against the N64.
The covered arm changed zero framebuffer words and returned `0x34`
for mismatched IRQ, marker and color. The one-cycle control passed.
The two native RAM packet SHA-256 values are
`5866d973a18fdf0734e5179a8a5b57057173630871bfc7c81c1c8064b7b249e3`
and `4cb35a651d0f0519f321649b3e4ff59acd568177d8dab64e2af86045b73fdec8`.

The exact ROM, raw USB and ares captures, screenshots and verifiers
are stored by ROM SHA-256 on the Accu64 validation drive.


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

## Tagged TMEM COPY16 holdout

Both seeds read back all 2,048 RGBA16 tags and preserved both
readback guards. After the same short upload used in #1104, seed A
and seed B produced different pixels that decode to the same eight
source tag indices. All eight indices lie outside the first 16
texels written by the short upload. The indices refer to the tagged
tile's linear source order.

| x | Seed A | Seed B | Source tag index |
| ---: | --- | --- | ---: |
| 0 | `EC25` | `0F99` | 1730 |
| 1 | `EC35` | `68C9` | 1731 |
| 2 | `EC05` | `5D39` | 1728 |
| 3 | `E555` | `1629` | 1621 |
| 4 | `F285` | `18B9` | 1832 |
| 5 | `F295` | `71E9` | 1833 |
| 6 | `F2A5` | `4B19` | 1834 |
| 7 | `EBF5` | `0409` | 1727 |

At 100 ms and one second, both seeds and the unseeded control held
STATUS `0E0` at END with MI.DP clear. The leading guard, second
row and trailing marker stayed at prefill. The original #1104
oracle matched `E10D`, `B0FE` and `AFFF` at x = 3, 5 and 7
during its own cold boot. Two earlier cold calibration runs of
ROM `8ec5e877590ae2ee273ce11b53cca253044b71bc3afec78f9a4e143666dc4a80`
repeated the same two decoded seed rows. The new rows and decoded
indices are retained as timing-independent pixel evidence.
[Fixture](rdp.md#tagged-tmem-holdout-for-the-steep-copy16-triangle)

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
[Fixture](cpu.md#ri-bank-beam-and-addressed-ref_row)

On the same ROM, sealed ares v17 returned `0xF`, a timeout at the
initial BANK edge in all four arms. The retained packet also
contains the selected machine-object hashes. RAM packet SHA-256
`2f6ddc478c92b1dc91436db05ad10618d1b4f4e9427b59c1e19f704049e119b5`.

## Same-start IMEM queue

The #1112 maximal read and 97-row incoming successor both start at
`13F0`. The #1108 same-bank control starts its successor at
`1FF8`. Before each of nine targeted #1112 repeats, the N64
reported PC `180`, STATUS `041`, resident word `340C2547`
and eight intact `FFFFFFFF` DMEM sentinels. The capture retains
the raw initial cursors and LENs from both the first and subsequent
repeats. Both RSP markers appeared each time, raw MI.SP appeared
with BUSY and FULL, and the successor continued after BREAK. The
complete image and guards matched, with terminal MEM `16F8`,
DRAM `5E2018` and both LENs `43000FF8`. The union of the
CPU-observed drain brackets was +124,047 to +124,514 Count.

The same-ROM sealed ares v17 capture matched all three #1112 repeats.
It retained the prelaunch sentinels, both markers and the terminal
cursors. The intermittent stale-cursor report concerns the original
standalone ROM
`b9c6933d3c63c7052d6fded057c48095c37b95bc308c0e0bc44668e11e55c632`,
whose second physical packet has SHA-256
`97a7b29004f5dbb83ea6bdc72fbb8ac50e30c339e4ce407bbf0186a27ccca008`.
[Fixture](rsp.md#incoming-imem-queue-with-the-same-destination-start)


## COPY16 first-row pixels

The original ID 1104 oracle scored three full RGBA16 values at both
the 100 ms and one-second checkpoints. A new cold boot of the exact
`173acf729e23c2727bed08dacd5281c7152be63ecae5e0e8984b48ec7392baab`
ROM repeated x = 3, 5 and 7 against its original separately captured
packet. Earlier calibration cartridges and the new integration
holdouts supplied additional rows with different low bits at x = 2
and x = 4.

| x | N64 qualified RGBA16 | Staged ares RGBA16 on the exact reference ROM |
| ---: | --- | --- |
| 3 | `E10D` | `A529` |
| 5 | `B0FE` | `A539` |
| 7 | `AFFF` | `A529` |

The remaining samples at x = 0, 1, 2, 4 and 6 were retained
as telemetry. All final runs reached END, held STATUS `0E0`,
kept MI.DP clear, and verified the leading guard, second row
and trailing marker against prefill. All three staged ares
values would trigger bit 6 under that oracle. Its stall and queue
results describe separate checks. Receipt
`accu64-1104-ares-copy-wrap-01.json` SHA-256
`7e08cd382d4770df66655e914c637443e93243187ddfc883aeb9d59f24a6d8ce`.
[Fixture](rdp.md#copy16-opcode-0d-and-edge-step)

- Original exact ROM USB wire SHA-256 `7e3346cede66692f473d3fc7ebde48ece144613945f5d03ca60c4f83669f09cd`.
- Independent exact-ROM replay USB wire SHA-256 `12ff680887cf4fb8f5d0b37594adadd9ead6381e8355e50046ff93c39fbf1f53`.

## RI refresh BANK period

Source `4f7c421` was built with the pinned SDK. Two NTSC N64
cold boots with Expansion Pak, EverDrive-64 X7 and four neutral
controllers ran the 644-row suite and targeted `RUN 1230` and
`RUN 1104`. ROM SHA-256 `56dd5954dfa55b79fd09acbbf3deb9d48d2d225544f2f4ea9b9ad940fa8d3441`. Both boot reports passed with
the usual ID 139 EverDrive exception and manual RDP skips. The
late link keeps the #1025 sample address at `0x8036B738` and
preserves its passing batch outcome. [Fixture](cpu.md#ri-refresh-bank-period-with-scanout-off)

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
at 389 still differed in shuffled runs. [Retained FullSync brackets](../tests/fixtures/paced-blanking.json)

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

## IMEM cursor observer controls

Source `31bfee9`, including the graphics-yield controls below, was checked
on the NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral
controllers using the pinned SDK. The console-tested ROM SHA-256 is
`0d4bb22d347098a0ae24f39a63010f6244a299ea78d6bbd8e7368c263333f9dd`.

396 passed cold, targeted and full warm reruns. All nine polling and nine
Count-only samples measured 26,400 payload bytes; all nine paired contrasts
were zero. Both complete batches had 643 rows. The standard 24/524 USB checks
and 14 targeted reruns completed, and 15 refresh cohorts replayed correctly.
[Controls and narrower bands](imem-cursor.md) ·
[Calibration and prior holdouts](../tests/fixtures/cursor-state.json)

The full suite still has calibration bugs: cold 711 measured 9,008 against
9,002–9,006 and 719 measured 9,007 against 9,008–9,011; warm 753 measured
4,188 against 4,181–4,187. The established X7 boot-format difference at 139
also remained. These are failing results, not a clean full-suite qualification.
The boot summary shows 228 matches, 141 timings in range, two outside,
262 observations, one expected breakpoint and eight planned manual skips.

This ROM supplied the summary, first results page and ID 24 detail for that qualification.
Their optical packets matched USB generations 1, 1 and 2 and were visually
checked, including `Git 31bfee9`. The warm summary capture was undecodable.
All 70 host tests pass, CI is green, and every commit boundary built and
passed its applicable host tests. Static storage ends at `8037B640`, leaving
about 530 KiB of base RAM.

Before the current-main rebase, normal holdout ROM
`8aaecbca4d1dbd1acef7fd5f91f8bf3ae1f013fc4fac435466448ea12d803556`
passed 396 cold/targeted/warm but exposed warm 719, 854/856 and 1022 failures.
The SDK-capped 4 MiB holdout ROM
`22b4b73b26314d54f0a75b6c73b268041a187d258369cd7804bd803e9e319925`
completed both 643-row batches, reporting resource skip 2 for 396 and preserving
heap/stack bounds and all 32 upper-memory canaries at every publication.
Its cold 379 result failed; warm retained only 139 and expected skips.
The integrated build retains the same 396 assembly and fixture addresses.

Source, ELF, raw USB, captures, excluded experiments and commit checks are
retained by ROM hash in the local archive. An Expansion Pak was physically
installed throughout; physical Jumper Pak and fresh PAL qualification remain
outstanding.

## Graphics-yield drain timing on NTSC

Two diagnostic ROMs ran on the NTSC N64 with an Expansion Pak, EverDrive-64
X7 and four neutral controllers. Each cold batch and 24 targeted reruns
captured all nine graphics-yield trials. Each ROM interleaved the controls
between cohorts while keeping its command and framebuffer addresses fixed.
The signed CP0 Count brackets below subtract opposite endpoints of the raw
DP and final SP observations in each trial.

| Setup and observation | Trials | Raw drain bracket | Final SP bracket width |
| --- | ---: | ---: | ---: |
| Original setup and observer | 63 | 268,062–268,570 | 59–236 |
| Original setup, MI-only final SP polling | 54 | 268,216–268,592 | 23–73 |
| Also blank vertical fetch and cross a field boundary | 54 | 266,038–266,388 | 23–73 |
| Also sweep offsets of 0–768 Count from the launch line | 54 | 266,038–266,431 | 23–73 |

Blanking vertical fetch and crossing the field boundary shifted the median
by 2,146 Count relative to the MI-only control. The widest final SP
brackets with MI-only polling all came from the first no-yield trial.
The other trials had 23-Count SP brackets. On the second ROM, aligning the
final graphics submission across the three arms gave a 385-Count pooled
span against the 384-Count control. Waiting for an AI length transition
and sweeping additional launch offsets also left wider spans. The normal
fixture uses a checked no-yield warm-up, native HSYNC and automatic
refresh, and keeps the same active two-descriptor AI FIFO in all arms.
[Test setup and scoring](rdp.md#graphics-rsp-yield-and-rdp-drain)

The diagnostic ROM hashes are
`94ee23ef7f7fb048dd226883a30fd21653c1d11d667d6cf467f88e6e0bc1ce7f`
and `ea7eb3c3b79b0403f08e6132715e970a1bd4e0a8bca16b4303210142ac79b3de`.

The first tightened build, ROM
`9f280a4463f77986b60dc0e750ea613103d35a8fd3cabe3fce00e4ab38f19c10`,
passed all 99 ID 381 trials and measured 266,045–266,225 Count. Its link
layout moved the ID 380 retrace code and widened the cold batch's
successor FullSync timing enough to fail ID 380. The final build keeps
the retrace routines and data buffers at the unchanged baseline
addresses and scopes the vertical blanking to ID 381.

The timing holdout ROM
`6a1efcd05e5eaa296e984293bc964a46dfca19372609432f0c81f90a10a688ab`
passed both 643-row batches, cold and warm, with the established X7
boot-format difference at 139 and eight planned manual skips. ID 380
passed both batches. The batches and nine targeted ID 381 reruns yielded
99 independent measured arms. The raw drain brackets spanned
266,056–266,223 Count, with midpoints of 266,078–266,201 Count. Every
final SP bracket was 18 Count wide, and the DP brackets were 26–27 Count
wide. The NTSC band is 265,900–266,500 Count. The test checks both
endpoints of every trial. The other TV modes retain the prior wide band.

| Graphics yields | Trials | Raw drain bracket, Count |
| --- | ---: | ---: |
| 0 | 33 | 266,056–266,222 |
| 1 | 33 | 266,066–266,192 |
| 2 | 33 | 266,066–266,223 |

That qualification's screenshots used source `ae1dc0f`, the pinned libdragon
SDK, and ROM SHA-256
`1ec5c9ae9d50bd4f37aadb8acccacad4a52182b73f1b81a54ad08abc769f5555`.
The NTSC N64 with Expansion Pak booted the ROM over EverDrive-64 X7
volatile USB with four neutral controllers. All nine cold ID 381 trials
fit 266,069–266,247 Count. The 643-row boot summary recorded 228
matches, 143 timings in range, 262 observations, one expected breakpoint,
and eight planned manual skips. The established X7 boot-format difference
at 139 was the sole mismatch. USB `RUN 24` measured 130 Count in its
129–130 band, and `RUN 524` reported all four controllers. The corrected
summary, first results page and ID 24 timing detail were visually checked.
Their optical packets matched USB generations 1, 1 and 2 respectively.

The local validation archive retains the source deltas, ELF files, ROMs,
raw USB receipts and the independent bracket checks by ROM SHA-256.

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
[Retained integration receipts](../tests/fixtures/integration-timing.json)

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
[Method and controls](access-state.md) ·
[Calibration and holdout receipts](../tests/fixtures/quiet-timing.json)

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
[their original preparation and bands](../tests/fixtures/precise-timing.json).

## Explicit refresh contention and timing audit

The NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral controllers
ran production ROM
`15281329ad02a245b46f31aba503693e57620b27d476fbbf80a1f4b6ef39242d`.
New observations 1100–1129 cover cached/uncached loads, SP reads/writes,
and RDP fills with matched refresh-disabled/enabled windows. All five groups
passed their data and device witnesses in cold, targeted and full warm runs:
15 cohorts, 960 samples. All 83 cache/refill baseline timings also passed.
USB checks included 24, 524, 35, 785, 791 and each new workload.
[Method and subsystem audit](refresh.md) ·
[Raw receipts and calibration holdouts](../tests/fixtures/refresh-contention.json)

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
[Method and controls](cpu.md#refresh-free-memory-baselines) ·
[Retained measurements and input hashes](../tests/fixtures/refresh-free-timing.json)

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

## DPC FLUSH after a COPY16 stall

A diagnostic ROM based on `16aa1c3` ran on the NTSC N64 with the
EverDrive-64 X7 and four neutral controllers. In one cold boot it ran
the completing controls in 1102, then reproduced the stepped Z-off
COPY16 stall in 1104. After each case, the guest set `DPC_FLUSH` with
a `DPC_STATUS` write of `0x20`, held it for 1 ms, then cleared it with
`0x10`. It acknowledged any pending DP interrupt and submitted a fresh
START/END range containing a tagged fill and FullSync.

| Case | DPC status before, during and after FLUSH | Fresh list cursor | Fill marker | Raw MI.DP |
| --- | --- | --- | --- | --- |
| 1102 control | `0x080 → 0x084 → 0x080` | Reached END | `0x6D27F5B3` | Asserted |
| 1104 stall | `0x0E0 → 0x0E4 → 0x0E0` | Reached END | Stayed at `0x18631863` | Clear through the 100 ms timeout |

The stalled pipeline remained busy through the timeout. The fresh list's
cursor demonstrated fetch progress while the fill and FullSync witnesses
showed that rendering had not recovered. The trial covered one FLUSH
pulse on this stall. Power cycling remains the verified recovery.

ROM SHA-256 `d3bf1e0e2f04a63e41d78da20f22498fe914de01ec5bc2175c1189bbc92942e3`.
USB transcript SHA-256 `0b20a7bb697560afcd9eb244d137c05ef16224197071d4eac1827dca62406ddd`.
Use the 1102 trace from report generation 2 and the 1104 trace from
generation 3. The diagnostic also emitted the generation 3 trace under
1102 when it reprinted that earlier result.

## Frozen and blocked COPY16 ranges

ID 1109 used the source in `102ffa8`, the pinned SDK, and
`ACCU64_RDP_FROZEN_QUEUE=1`. ROM SHA-256
`aa1106b3653aec97a6ea68a9aecabaf4addad52726b8d5af6737854686c6661d`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers passed all three arms on `RUN 1109`.
Both startup batches included the planned manual skip. Each
corrected optical packet matched its USB generation. The
diagnostic layout moved the timing-sensitive #378 buffers and
that row exceeded its standard timing band. Both build modes
passed compilation and the standard build retained the established
DMA arena address. [Fixture and cold-restart procedure](rdp.md#frozen-and-blocked-copy16-ranges-with-pending-start-and-end)

The open control painted both primary markers, completed SP,
ACKed it, then offered the successor END. The successor painted
and raised a fresh DP after the earlier primer ACK. The two
frozen arms observed START_VALID first at `562`, then both
pending bits at `762`. An ordinary SP completion at PC `634`
and status `243` arrived against that same pending tuple. Its
ACK cleared raw MI.SP and retained both pending DPC addresses.

| Arm | Primary CURRENT minus primary START at first observation | STATUS just before clear | STATUS at endpoint | Raw DP observation |
| --- | ---: | --- | --- | --- |
| Open | `0x2000` | `0E8` at END sample, FREEZE already clear | `080` | Already asserted at the post-clear MMIO sample |
| Healthy frozen | `0x0F0`, within the triangle packet | `762` | `080` | +2,467 to +2,488 Count from clear |
| Stalled frozen | `0x1E0` | `762` | `760` | Clear through 16,377 Count from clear |

Raw SP sample minus successor END sample was −547 to −537
Count for the open arm, +3,537 to +3,552 for the healthy
frozen arm and +3,496 to +3,499 for the stalled arm. The
stalled arm retained its CURRENT through the hold and
post-clear window. Its before-triangle marker was present,
with the primary trailing and successor markers untouched.

On the exact ROM, selected Mupen v24 and ares v17 passed the
open arm. Their healthy frozen arms held the cursor at the
primary START while the offers were pending, with STATUS
`762` and `7A2` respectively. Both independently raised
and acknowledged SP. After clear both painted the primary
trailing marker and timed out with no successor marker and
no raw DP. Mupen reached the primary END at `6A8`. Ares
reported CURRENT zero at `0A8`. Both returned `00003000`.
The healthy-arm failure stopped the sequence before the
covered-triangle arm on both reference engines.

- N64 boot 1 USB wire SHA-256 `bc47b8e260c6712b4baac972c674cd05fd6c3805abe174f751bde9c1dddecb66`.
- N64 boot 2 USB wire SHA-256 `05ca8c1ed1b147b4950415a84e252e369e76f3f12757c44547c296616837363d`.
- Mupen v24 exact-ROM RAM packet SHA-256 `9e35d170c3adfcfd287e0a73cb949621b95bfc5d0ca15c734a81e87347750a1f`.
- ares v17 exact-ROM RAM packet SHA-256 `a57550c2d93c11dbee316bc579f18d12061d6cef83e5fa0d1004614f43236579`.


### Scored frozen CURRENT and mapped command custody

The exact ROM
`66e3bd7fa184457af1fac8e4f4181954af60197e1a7e416f5689801daadc2eca`
passed all three original #1109 arms and all six fill-only latch arms
on each of two cold direct SummerCart64 boots. The console was NTSC with
Expansion Pak and four neutral controllers. Each cold interval was
5.030 seconds. Both full default suites matched all 1,015 outcomes
from current main `707e10e` on the same console.

The stricter original score confirms the healthy +0xF0 and blocked
+0x1E0 at all seven held samples, with healthy prefill intact and the
blocked first marker painted. The existing X7 transcripts also pass
the new cursor and marker checks. Their healthy thaw-to-DP bracket
remains +2,467…+2,488 Count. The direct SC64 original arms measured
+2,375…+2,407 Count, and the unchanged main control measured
+2,386…+2,406. The older exact-ROM ares and Mupen packets under lock
`a49d2fc7` fail all seven new healthy cursor checks with offset zero.

The fill-only follow-up held CURRENT at `0x13F4B0` (+0xF0) throughout.
The before-pending, START and END samples gave STATUS
`162→562→762`. Both address latches survived the independent SP
BREAK and MI.SP ACK. Markers remained prefill and raw MI.DP was
clear during the hold.

| Follow-up observation | Two cold SC64 boots |
| --- | --- |
| Source rewrite at primary +0x24 and +0x124 | RDRAM held both new color operands |
| Primary draws after the rewrite | Original early color `4CB94CB9`, new late color `07C107C1` |
| Duplicate START write `2615F8` | Visible START stayed `2615C0` |
| Second END write `261630` | Replaced `261668` with CURRENT and STATUS unchanged |
| Short successor after thaw | The first and second markers painted, the long extension stayed prefill |

All visits retain the independent SP and DP assertions and ACKs
and clean output guards. The controls witness command-byte custody
and visible draw effects. Silent parser issue remains unobserved.
Thaw-to-DP is recorded separately for the fill-only sham
(+2,303…+2,459 Count), overwrite (+2,303…+2,387) and latch replacement
(+2,263…+2,337).

Both pinned native captures on the scoped fill-only ROM complete
all six visits, retain the first START and replace the pending END.
Both park CURRENT at START and draw both replacement colors. Ares
reports held STATUS `7A2` and Mupen reports `762`. The native
ROM, build manifests, both physical ROMs and transcripts, and raw
and decoded observations are in
`Accu64Validation/runs/66e3bd7fa184457af1fac8e4f4181954af60197e1a7e416f5689801daadc2eca/`.
The archive also retains the COPY-based pilot separately. It twice
stalled at +0x1E0 on the reverse-order overwrite visit after thaw.
[Fixture and decoder](rdp.md#command-custody-and-pending-address-writes-under-freeze)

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
[Fixture and build option](memory.md#cpu-parser-and-weighted-pointer-traversal)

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
[Head-load stage comparison](coverage.md#early-head-load-retrace-deadline)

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

## AI setup for the retrace deadline

The standard #380 ROM built from `759ec98` with the pinned SDK
has SHA-256 `08248852cff94214884e8908c2c5554fbc3e70225e32666a686a929055f05e14`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers passed #380 in the 612-row startup batch
and on targeted reruns. Both raw AI_STATUS samples at the #380
gate were idle with AI_LEN zero. The gate performed no drain on
those runs. All 3 corrected optical packets matched
their USB generations. Boot 2 had a USB-verified result and its
summary image yielded no optical grid. The standard ROM retains
the calibrated paced-scanout and DMA buffer addresses. [Setup procedure](ai.md#disabled-descriptor-setup-for-380)

The separate ID 418 diagnostic ROM SHA-256 is
`405c620330e745ae68056ab062f95851c6521c0add2d69aaf048e3c3a6b617b3`.
Its cold and targeted runs both verified the clean control,
disabled raw LEN writes 0 and 7, and a disabled 512-byte buffer.
The N64 posted MI.AI for both zero writes and already reported
BUSY/FULL clear at the first sample. With no bytes left to play,
the diagnostic exercised the shared bounded enable/drain/disable
and retained the pending MI.AI. The nonzero control stayed BUSY
with LEN `00000200` and its interrupt pending through the gate.
Fixture cleanup drained that private buffer afterward.

| Diagnostic arm | BUSY/FULL at first sample | AI_LEN at first sample | Gate outcome | Empty drain Count |
| --- | --- | --- | --- | ---: |
| Clean | `00` | `00000000` | Idle | — |
| Raw LEN 0 | `00` | `00000000` | Idle, drain exercised | 47,177–47,241 |
| Raw LEN 7 | `00` | `00000000` | Idle, drain exercised | 47,098–47,102 |
| 512-byte descriptor | `10` | `00000200` | Occupied and preserved | — |

The diagnostic build moves the paced-scanout buffers and is used
for the setup controls. The standard ROM qualifies the VI/DP
ordering. The qualified #380 receive-order measurements remain
the hardware reference for those schedules.

The original selected ares v17 guard receipt for the earlier
`4f76afe4…` qualifying ROM observed SP_STATUS `00000001`,
AI_LEN `00000000` and AI_STATUS `41100000` with the CPU guard
returning skip 1. Raw status identifies BUSY with FULL clear.
The host reported DMA enable clear. The N64 diagnostic
witnesses a cleared BUSY by its CPU sample and exercises the bounded
empty drain. The older ares BUSY-zero state is a startup observation.
`accu64-380-ares-v17-guard-01.json` SHA-256
`08ebcf0fad310bbbf65b60fbaddf2b11a9898d326b075d0d67d1ec98f780cf79`.

After console validation, the same standard ROM on pinned ares v17
recorded SP_STATUS `00000001`, AI_STATUS
`41100000` / `41100000` around AI_LEN
`00000000`. Gate disposition 3, #380 result
`DIFFERENT 00003001`. The passive host
reader exported 12 title-style receive traces, with second tokens
3, 3, 3 in the two-long arm.
The old AI guard no longer hides the VI queue behavior. The two
single-long arms drop token 2 on ares and keep it on N64. The
combined result also flags the original active-prior early arm.

| Title work, passes before/after | N64 raw VI minus consume, Count | ares raw VI minus consume, Count | ares minus N64, Count |
| --- | ---: | ---: | ---: |
| 2/2 | +40,338 to +41,365 | +34,184 to +35,192 | -7,181 to -5,146 |
| 10/2 | +16,949 to +18,124 | -3,368 to -326 | -21,492 to -17,275 |
| 2/10 | +16,437 to +18,031 | -3,345 to -325 | -21,376 to -16,762 |
| 10/10 | -8,017 to -5,562 | -40,127 to -36,680 | -34,565 to -28,663 |

- ares result packet SHA-256 `80be43045856c3a025237057934e8cd810fda5c2df34ecd468d47ab7d59c98af`.
- ares setup and title trace SHA-256 `3f56153bf87627af431a07fd53a42c750a4b95d8e55b1c45fc2e8bad234f5fe4`.
- Standard boot 1 USB wire SHA-256 `b98cae6ada84acfd5041fe96fb445344b34a1b7894f6244f7360a566f2297908`. Text SHA-256 `ce3482ffce58c8cbb390652607e894de8379fbb97baf86dd36dd78a6931078a7`.
- Standard boot 2 USB wire SHA-256 `2c4a0370da25a50ec1ce4d20bb92c799253d7426b4769598dc8f1a504714063d`. Text SHA-256 `f5f3a8e870f134e5d0ed2ebd6d27d643fb3585dd3d61d245750e1d569f776938`.
- Diagnostic USB wire SHA-256 `0b343427fbcf22bd0ac0e048cb3c327ae7cf98e59fd1fc1f198f42457dd774dc`. Text SHA-256 `9d315dcb2a0dd3c31c4e45ea1951dc8f71a7e524c54f305bc6a52565dbd7ad86`.

## Title-style work around graphics receive

The extended #380 was built from `5381fb8` using the pinned SDK.
ROM SHA-256 `4a36a652123b1267595c78b4a3b1a036e23868c1e69d6226ee0810952e51c8a1`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and four
neutral controllers passed the 612-row startup batch and targeted
`RUN 380`. All 6 corrected optical packets matched their USB
reports. ID 139 retained the usual X7 boot difference. The established
paced scanout and DMA buffer addresses were retained.
[Title-style schedule](rdp.md#title-style-work-around-graphics-receive)

In every arm the graphics completion was already queued and received
before the second raw VI. Each single-long control freed the one-entry
VI slot before that edge and accepted token 2. With both phases long,
the second VI handler ran during post-receive work, dropped token 2 and
left token 1 in the slot. The second VI receive consumed token 3.
The sampled Count windows include the build and polling traffic.

| Targeted arm, passes before/after | Before work, Count | After work, Count | Raw VI minus graphics return, Count | Raw VI minus first token consumption, Count | Second token |
| --- | ---: | ---: | ---: | ---: | ---: |
| 2/2 | 8,677–9,637 | 6,101–6,460 | +46,509 to +47,588 | +40,292 to +41,133 | 2 |
| 10/2 | 32,888–32,959 | 6,211–6,416 | +23,295 to +23,423 | +16,716 to +17,055 | 2 |
| 2/10 | 8,770–9,000 | 30,664–30,962 | +47,176 to +47,504 | +16,257 to +16,395 | 2 |
| 10/10 | 32,355–32,957 | 30,530–31,122 | +22,686 to +24,721 | -8,088 to -6,524 | 3 |

On the exact synthetic ROM, selected Mupen v24 kept token 2 in
all three two-long repeats. Its first consumption preceded the
second raw VI by 14,796–16,361 Count, a signed slack difference of
+20,613 to +24,449 Count against the N64 startup samples. The
result also flags the independent prior-DP timing check. The ares
v17 headless reader exited before yielding a packet for this ROM.
Mupen RAM packet SHA-256
`40a3e249cedbd04a376bd8aaa22f5f774ade3633b5916b9eabbda0eca82a6570`.

The game counterpart, `cursor-q125-title-events-comparison-01.json`,
records 49,896–49,897 µs over three fields on the four physical
controller lanes. Relative to request 125, graphics receive returned
at +1,259,680 Count. The second VI post dropped at +1,456,857.
First VI receive began at +1,545,181, and the second receive consumed
the third token. The selected native replays consumed the old token
before the second handler post. The exact-ROM game observations
motivate this order. #380 uses private data, a matched VI phase and
its own measured timing.

The comparison receipt SHA-256 is
`f9230bd2dfa86bf5cca48d8061eddfc34cb44349700807446ef718650defc05f`.
The physical game packet SHA-256 is
`407bdd867ca6ec83d177d67d3103372d062a493db17f613a70bf124c81df67f4`.

- Boot 1 USB wire SHA-256 `c0bd045fb0b913c6e8cc97bd5a7963388be4fec3f282e3c2fe637ab14ce2471f`. Text SHA-256 `d1e4eaf636efdae5442a31b4dbe9d54c4fceab6a2cf9fa9a199e9d0472c562da`.
- Boot 2 USB wire SHA-256 `5a5c9fd4f6bdfcaf4c331b1fcdb94dab34bd08997a5c93403869c5d690e4f6ad`. Text SHA-256 `7ca8ded977b1cd56d3540b8b55d8b3b4f015005cc71f8263591f60600c4d8dec`.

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
[Fixture and decoder](memory.md#phased-cached-workload-across-vi-and-sp-delivery)

## CPU and graphics deadlines at a one-slot VI mailbox

ROM `6001d2fe83c16b3ce6b6957e295f847ce3a48367655c41d866e03aadb0ef9148`
completed all 81 arms across three independent cold direct
SummerCart64 NTSC boots, with an Expansion Pak, four neutral
ports, and libdragon `e356bf3f56f7`. The first two boots set the
reference ranges. The third passed the CPU, graphics and deadline
grades. The verifier allows 4,096 Count around the measured CPU
and deadline intervals and 2,048 for graphics edge intervals.

The CPU starts at +510,000, +577,000 or +660,000 Count from the
first observed VI. The RSP releases at +749,000, +770,000 or
+776,000. Every arm checks the same walk checksum, pixels and
guards. Across visits the CPU took 192,684…196,753 active Count
and 201,107…212,248 wall Count. The RSP-release-to-raw-DP
bracket ranged from +9,345 to +19,808 Count.

| CPU start / RSP release | CPU finish minus second post | Raw DP minus second post | Graphics receive wait | First VI receive minus second post | Second field received |
| --- | ---: | ---: | ---: | ---: | ---: |
| 577,000 / 749,000 | −2,882…−2,371 | −16,584…−13,753 | 79…126 | −2,745…−2,210 | 2 |
| 577,000 / 770,000 | −4,387…−3,872 | +314…+1,053 | 4,997…5,199 | +669…+1,243 | 3 |
| 660,000 / 749,000 | +79,438…+87,849 | −16,795…−14,192 | 76…189 | +79,576…+88,072 | 3 |

For the three RSP release times in order, the early CPU start
received fields 2, 2, 3 on its second receive. The middle start
received 2, 3, 3 and the late start received 3, 3, 3. Every arm
first received field 1. The near-deadline graphics pair holds the
CPU start fixed. The early graphics pair also shows a drop with
the graphics token ready and the CPU still working at the VI post.

Both pinned emulators passed functionally. At the 577,000 /
749,000 point, Mupen `4ed92d59` and ares `7e095cd1` consumed
field 3 because the CPU finished later. Mupen also consumed field
2 at 510,000 / 776,000, where the console waited for graphics
through the second post. The raw timestamps preserve these
different causes of the mailbox result.

In the motivating SM64 direct-SC64 capture at q117, first VI
receive returned +202,289 Count after the second post attempt.
Ares and Mupen were −59,227 and −184,798 Count on the same
diagnostic. The standalone bounds come from the authored workload.
The ROM-indexed archive under
`Accu64Validation/runs/6001d2fe83c16b3ce6b6957e295f847ce3a48367655c41d866e03aadb0ef9148/`
preserves the cold wire data, exact native packets, receipt pins
for the motivating comparison and the default-suite comparison.
[Fixture and decoder](rdp.md#cpu-and-graphics-deadlines-at-a-one-slot-vi-mailbox)

All 853 default outcomes matched by ID. The strict #1157 host
checker reported −808 bytes at the first blank draw opening
against its −800-byte lower bound. A repeat cold boot of the
pre-change ROM reproduced the same checkpoint and result. Both
runs measured the idle cursor 260–331 Count after the first END.
The archive records both strict-check failures and the byte-identical
default overlay payloads.

## Raw DP and graphics publication at the VI mailbox deadline

Standalone ROM
`c0cec6d8587d5e1d282d38c8d51314dbd2e8b4c13de3c9860815ce04ff222ef8`
completed all 54 arms on two independent cold NTSC direct
SummerCart64 boots. Both used an Expansion Pak, four neutral ports
and libdragon `e356bf3f56f7`. The guest verifies the RSP completion,
terminal DPC state, render markers, CPU work, guard words and all
post and consumption events independently.

| Schedule | Raw DP minus second VI handler | Graphics post minus second VI handler | DP already ACKed at second VI | VI tokens taken |
| --- | ---: | ---: | ---: | --- |
| Early DP and immediate post | −25,285…−24,678 Count | −25,022…−24,464 Count | Yes | 1, 2 |
| Early DP and held post | −25,431…−24,790 Count | +4,417…+16,434 Count | Yes | 1, 3 |
| Late DP and immediate post | +4,626…+5,272 Count | +4,888…+5,384 Count | No | 1, 3 |

In both loss schedules the consumer is already waiting, the graphics
queue is empty, the graphics owner is still live and token 1 remains
queued. The held-post case delays publication by 29,387…41,376
Count from DP acknowledgement. Its release-to-raw-DP interval
relative to the early control is −313…+283 Count across paired
visits. After the first take, the first successful VI post is token 3.

Pinned ares `841f2315` passes all three schedules. Pinned Mupen
`7752523d` passes the held-post arm and accepts token 2 in all
nine late-DP visits. Its raw DP in those visits precedes the second
VI handler by 4,185…4,623 Count. Both engines pass the independent
render and queue-consistency checks on this exact ROM.

The physical SM64 order witness places both tutorial drops while
the game thread was waiting on an empty graphics queue with a live
display owner. The drops were +1,515,958 and +1,503,341 Count
after the previous controller request at q1696 and q1702. That
observation motivates the two loss arms.
The delay in the held arm is selected software behavior on the
test ROM. The game witness leaves its raw-DP and publication
ordering open.

The full default suite matched all 853 outcomes by ID on cold direct SC64
boots of current main `a78313e` and candidate `93bc4af`. Main
reproduced the known #1157 strict opening sample of −808 bytes. The
candidate passed the separate strict check. The original standalone
mailbox ROM and its rebuilt counterpart have identical loaded ELF
segments.

The exact ROM, raw USB and native packets, signed brackets and
full startup comparisons are in
`Accu64Validation/runs/c0cec6d8587d5e1d282d38c8d51314dbd2e8b4c13de3c9860815ce04ff222ef8/`.
[Fixture and decoder](rdp.md#raw-dp-and-graphics-publication-at-the-vi-mailbox-deadline)

## Active DPC at the VI mailbox deadline

Standalone ROM
`78f912a5a3f6256e30a454d6e89f90f2b5201ec25428c2bdb9aaa1e105ec75c0`
completed 36 arms per cold boot on two independent direct NTSC
SummerCart64 boots, with four neutral controllers, an Expansion Pak,
and libdragon `e356bf3f56f7`. The original deadline and publication
cartridges retain identical loaded ELF segments.

| Command arm | Offered bytes | Unread at the second VI | RSP release to terminal CURRENT | RSP release to raw MI.DP | VI tokens taken |
| --- | ---: | ---: | ---: | ---: | --- |
| Short NoOp | 568 | 0 | −29…+523 Count | +145…+742 Count | 1, 2 |
| Short draw | 568 | 248 or 328 | +295,953…+321,735 Count | +296,310…+321,601 Count | 1, 3 |
| Padded NoOp | 33,080 | 0 | +8,096…+8,747 Count | +8,275…+8,645 Count | 1, 2 |
| Padded draw | 33,080 | 32,760 or 32,840 | +304,131…+304,964 Count | +304,607…+304,882 Count | 1, 3 |

At each loss, START and END describe the accepted range and both pending
bits are clear. STATUS is `160` or `168`, with DMA, command and pipe busy.
MI.DP stays clear throughout the 69–96 Count DPC aperture and IRQ routing
is enabled. The receiver is waiting on an empty graphics slot with a live
owner. It retains token 1 and later receives token 3. The drained NoOp
controls have STATUS `80` and already acknowledged DP by that VI. Every
arm passes the independent surface and SP/DP ACK checks. Short-draw phase
2 in the reversed visit has a distinct late mode on both boots and stays
in the reference. The terminal CURRENT-to-DP brackets include zero at the
available polling resolution.

Pinned ares `841f2315` reproduces the exact second-VI unread bytes and
mailbox outcomes. Its padded draw reaches terminal CURRENT
28,376–29,678 Count late and raw DP 28,622–29,120 Count late. Its padded
NoOp raw DP is 7,761–8,499 Count early. Pinned Mupen `7752523d` drains
all draw arms before the second VI and always consumes tokens 1 and 2.
Both engines pass the functional render and mailbox consistency checks.

The physical tutorial samples at q1696 and q1702 give 29,728 and 41,040
unread bytes at the lost posts, with DMA busy, no pending START/END and
MI.DP clear. This standalone test uses private fills, marker pixels and
NoOps. The reference bands come from the authored fixture.

The complete default startup batches matched all 853 outcomes by ID
on current main `50266e4` and candidate `d631b2b`. Both current-main
boots pass the strict #1157 decoder and record −728 bytes at the first
blank opening. The candidate records the documented −808-byte opening.
The archived pre-change `a78313e` boot has the same raw CURRENT, STATUS,
MI and Count brackets at that opening, including the later idle read.
All three default ELFs differ only in the displayed revision.
The original #1157 timing bound remains in effect.

The exact ROM and independent wire captures, pinned emulator packets,
signed timing contrasts and full startup comparison are in
`Accu64Validation/runs/78f912a5a3f6256e30a454d6e89f90f2b5201ec25428c2bdb9aaa1e105ec75c0/`.
[Fixture and decoder](rdp.md#active-dpc-at-the-vi-mailbox-deadline)

## Accepted graphics backlog at the second VI

Standalone ROM
`813b28fad04290c02cc14d82e2ea1357dfd1dfa00c0bc48ecf667a9b649d8c83`
with libdragon `e356bf3f56f7` completed eight arms per boot on three
direct cold SummerCart64 NTSC boots with an Expansion Pak and four
neutral controllers. Every arm completed the same SIG0 request,
yield BREAK, resume, final END and final SP BREAK. The whole rendered
surface and guards matched. The receive and second-VI apertures
both show the same mapped START with clear pending latches.

The accepted arms at the second VI have 32,624 or 32,704 unread
bytes, according to the phase. The deferred arms have exhausted
their accepted prefix and the final END has yet to issue. Both
arms have the same live graphics owner, an empty completion
mailbox and raw MI.DP clear around the second-VI DPC sample.
On all 24 trials the second VI post finds token 1 still queued.
Graphics publication follows the two ACKed completion events,
then the two VI receives return tokens 1 and 3.

| Phase and END arm | Raw DP minus graphics receive entry, Count | First VI take minus second VI post, Count |
| --- | ---: | ---: |
| Earlier, accepted | +97,593…+99,174 | +19,537…+21,079 |
| Earlier, unissued | +393,822…+394,863 | +315,883…+316,410 |
| Later, accepted | +265,157…+265,946 | +187,029…+187,608 |
| Later, unissued | +393,862…+394,815 | +315,933…+316,357 |

For matched visits, deferring END adds +294,818…+296,790 Count
to receive-to-raw-DP in the earlier phase and +127,937…+129,658
in the later phase. The terminal-CURRENT-to-DP contrasts include
zero in both phases. The third boot repeated every ownership and
queue outcome. It extends several of the narrow software timing
envelopes from the first two boots by under 500 Count. The signed
per-visit comparisons and all three raw packets remain in the
reference set.

Under lock `f48b11acb7a1`, Mupen build `553ad084afc6` already
has CURRENT at END and the accepted arm's completion queued when
graphics receive begins. Both accepted arms return tokens 1 and 2.
Ares `3b2b44684681` has the accepted unread backlog at receive,
then completes the earlier phase before VI post 2 and also returns
1 and 2 in that phase. It returns 1 and 3 in the later phase.
Both engines return 1 and 3 when the final END is withheld. All
pass the rendering and functional SP/DP/VI checks. The newer
Mupen build `3911fe1f1f69` under lock `5e19a1ab18a1` repeats the
older Mupen packet byte for byte.

This is a linear-list holdout with a withheld END control. The
late-tutorial direct-SC64 packet `b3b5ddee79ec` motivates the same-owner
receive aperture. The measured bands above come from the standalone ROM.

Independent default-suite cold runs of baseline `9ac15b0` and
candidate `6fe33c3` matched all 873 outcomes by ID. Their loadable
payloads differ only in the displayed revision. All four prior
mailbox cartridges rebuilt byte for byte.
The exact ROM, cold wire captures, reference builds, signed
comparisons and full startup transcripts are in
`Accu64Validation/runs/813b28fad04290c02cc14d82e2ea1357dfd1dfa00c0bc48ecf667a9b649d8c83/`.

[Fixture and decoder](rdp.md#accepted-graphics-backlog-versus-an-unissued-end-at-the-second-vi)

### Service from accepted END through graphics receive

The same standalone ROM and three cold packets also bracket service
from final END acceptance. The decoder carries the last pre-offer
observation and the first CPU sample of accepted END into every
signed interval. It keeps terminal CURRENT, raw DP, DP ACK,
graphics publication and receive return distinct. The deferred-arm
receive begins 82,427–83,463 Count before acceptance on the console.
Command bytes, final END and both reciprocal visit orders are fixed.

| Accepted arm | N64 acceptance to raw DP | Selected ares | Selected Mupen |
| --- | ---: | ---: | ---: |
| Earlier | +341,333…+343,469 | +318,746…+320,007 | +7,668…+8,873 |
| Later | +334,358…+335,686 | +318,391…+319,318 | +7,668…+8,502 |

These are Count brackets. The matched ares-minus-console residuals
are −24,322…−21,569 and −17,295…−15,040 Count, respectively.
Mupen-minus-console is −335,801…−332,460 and −328,018…−325,856.
Across both phases the acceptance-to-terminal CURRENT residual is
−24,874…−14,671 Count for ares and −336,006…−325,554 for Mupen.
The residual ranges for terminal CURRENT to raw DP and raw DP to
graphics post include zero for both engines. The service lead is
already visible at terminal CURRENT.

The independent late-tutorial ares receipt `cae8abf69aad` uses
measuring ROM `d53de6d59524` and build `3b2b44684681`. It
records 6,880 matched controller inputs. At next-wire 1695 and
1701 it observes 42,488 and 41,368 accepted unread bytes with
STATUS `168` on the sole resume in each owner generation. The
console has 14,344 and 6,560 accepted unread bytes at first resume
and resumes a second time in each window. Mupen sees zero unread
at its first resume. At the pre-ACK CPU stamp all three report
terminal CURRENT and END `231BF0`. The ares pre-ACK stamps bracket
−263,335…−262,940 and −355,501…−355,132 Count relative to receive
entry. The console stamps bracket +469,045…+469,376 and
+505,095…+505,424. These are game-level samples of an accepted
range and a later pre-ACK observation. The acceptance-relative
bands above come from the authored fixture.

The repeated default cold runs at `d0a6d3a` and `b6f8526`
match all 873 outcomes by ID. The initial baseline recorded
the #544 reset-reply bitmap `00000002`. The first candidate
reproduced the #1160 four-row list-placement outlier at
−86…−6 Count. Both exact-ROM repeats passed.

The re-decoded packets, signed per-visit comparisons and
research receipt pins are in
`Accu64Validation/runs/813b28fad04290c02cc14d82e2ea1357dfd1dfa00c0bc48ecf667a9b649d8c83-acceptance/`.


## Mixed incoming IMEM and DMEM FIFO

ID 1108 was built from `910f040` using the pinned SDK. ROM
SHA-256 `f9edea4be4920b8fa37745a39c5df07a58ba73b383afb3500ee78fd10cb920ab`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and
four neutral controllers passed the 612-row batch and targeted
`RUN 1108`. Each run exercised three repeats of the four arms.
The opposite-direction #393 control passed in both batches and
targeted reruns. ID 139 retained the usual X7 boot difference.
Each batch recorded 228 matches, 143 timings in range, 231 observations,
one expected breakpoint and 8 manual skips.
All 6 corrected optical packets matched their USB
reports. [Standalone schedule](rsp.md#mixed-incoming-imem-and-dmem-fifo)

IMEM `13F0` with `RD_LEN FFFFFFFE` owned the engine first, as
witnessed by the primary's address range, local bank and LEN
aliases. In the early mixed arm, RSP BUSY/FULL changed from
`10` to `11` while both LEN aliases still described the IMEM
read. HALT and raw MI.SP arrived while the IMEM read was active
and FULL remained set. The successor later became active with
FULL clear and the new local bank. In the after-drain arm the
old terminal LEN was `FF800FF8`. BUSY/FULL changed from `00`
to `10` as the DMEM read became active before BREAK. CPU
polling can report the late successor, HALT and raw MI.SP
in one bracket. Both placements retained the raw interrupt
through drain and cleared it on ACK.

The mixed successor copied all 776 bytes starting at DMEM
`0070` from the aligned private source. Both guard qwords
survived. The terminal local cursor was `0378`, and both
LEN aliases read `43000FF8`. The same-bank successor applied
the same geometry at IMEM `1FF8` and ended at `1300`.
Both arms verified the complete expected IMEM image and the
short payload tags `B1500000` and `B2600060`.

| Targeted run from SP release | First HALT, Count | First raw MI.SP, Count | Successor active, Count | Drain, Count |
| --- | ---: | ---: | ---: | ---: |
| DMEM early | 0–1,010 | 0–1,010 | 122,956–123,510 | 124,089–124,550 |
| DMEM after drain | 122,818–123,424 | 122,813–123,272 | 122,813–123,272 | 123,980–124,280 |
| IMEM early | 0–452 | 0–452 | 122,970–123,307 | 124,133–124,430 |
| IMEM after drain | 122,837–123,084 | 122,837–123,084 | 122,837–123,084 | 123,998–124,283 |

The targeted early-minus-after-drain completion brackets were
-179 to +548 Count for DMEM and
-109 to +425 for IMEM. The startup
DMEM-after-drain arm spanned 123,996–149,187 Count
across both boots. Startup, targeted runs and native timing share
the same DMA geometry, with launch and observer state retained
in the raw brackets. Count is informational.

Pinned Mupen v24 reported `0x1E1E1E1E` in #1108. It copied
the correct payload and guards, with both transfers drained at
the first BREAK observation. The early DMEM drain observation
differed by -124,569 to -123,295 Count from the N64 startup band.
Pinned ares v17 matched #1108. Its early DMEM drain differed
by +1,394 to +2,152 Count. The sealed frontend reached its
packet deadline, so this capture extends only the host reader's
frame limit and retains the selected machine objects.

- Boot 1 USB wire SHA-256 `c4ce4a773497745a92426127ae2c5f0af596475762a10d3fd521dadab38b2987`. Text SHA-256 `4ed660fe9b2a08a8b0f1f5d3875fe9cb6b725772cdcae1e5cae0710448aae97e`.
- Boot 2 USB wire SHA-256 `d62afccf187c78c4ea0eb96a58e1519cc992c9db094fde9f007c47fa0896972d`. Text SHA-256 `ea87def62847b7a507126438dbc898e68302ea49702c43b82d9b48a42609cd6e`.
- Selected Mupen RAM packet SHA-256 `7fa7334cb2cecc4db26e697e4ff912781b38c9cbcc71f8ab70796b2fd26c46ab`.
- Selected ares RAM packet SHA-256 `9ef43c5b7d884d2713aff1326c3c90bad2017881411739fd18207d71ccad7ff7`.


### Independent mixed FIFO cold boots

The synthetic research ROM
`c929a1a2c3455780370d769125d3390fb0579652fea6621ae3204ccc6ee8b809`
passed both same-bank controls on two independent cold boots.
In the early mixed arm, BUSY/FULL changed from `10` to `11`,
and both LEN samples still matched their pre-offer values.
Raw MI.SP appeared at PC `230` with STATUS `4F`, before
the DMEM successor became active with STATUS `47`. In the
after-drain arm, BUSY/FULL changed from `00` to `10`, and
the successor was active when MI.SP appeared. Both arms ended
at MEM `0378`, DRAM `3502A0`, and RD_LEN/WR_LEN `43000FF8`.
All 194 DMEM words and both guards matched. ACK cleared MI.SP.

| Research boot | Early MI.SP, Count | Early successor active, Count | Early drain, Count | After-drain arm drain, Count | Early minus after-drain, Count |
| --- | ---: | ---: | ---: | ---: | ---: |
| 01 | 608 | 248,146 | 250,764 | 247,527 | +3,237 |
| 02 | 626 | 249,069 | 250,971 | 248,445 | +2,526 |

These are release-relative sample times for the research ROM.
It uses overlapping RDRAM sources and an uncached CPU observer.
#1108 uses disjoint sources and cached observer code, and scores
the active descriptor behind each LEN alias. The progression
within that descriptor can change the raw LEN words between
samples. The parked game capture leaves the accepted successor
unidentified.

- `mixed-bank-queue-n64-01.json` raw packet SHA-256 `2e44ad6555541fbf367b8d60bd76763bb27d7bf975293204ba9fb9a898825b89`.
- `mixed-bank-queue-n64-02.json` raw packet SHA-256 `13a9561564e0925eadf11c7516c34e94f351bc396e6df86b63eceb92c5eb4bf9`.

## Queued wrapping IMEM DMA across HALT

IDs 1106–1107 were built from `392e599` with the pinned SDK. ROM
SHA-256 `bc8687a5d8125f581cd0843dce5a44df656b78a856b6acee3f3615fce0dd33dd`. The NTSC N64 cold-booted
twice with Expansion Pak, EverDrive-64 X7 volatile USB and four
neutral controllers. #1106 passed in the 611-row batch and in a
targeted run. #1107 passed when selected last on both boots. ID
139 retained the usual X7 boot difference. Each batch recorded
227 matches, 143 timings in range, 231 observations, one expected
breakpoint and eight manual skips. All six corrected optical
packets matched their USB reports. [Standalone schedule](rsp.md#queued-wrapping-imem-dma-across-halt)

The first FullSync was observed and acknowledged before each mode.
#1106 held DPC STATUS `080`. #1107 held `0E0` with CURRENT at
its private END and raw MI.DP clear. On both modes the RSP had BUSY
and FULL set at HALT and the first SI reply. The primary read
advanced while halted, and the tagged successor ran and drained to
its own terminal addresses before the second SI reply. The
terminal payload, guards and both SI replies matched.

CPU HALT and the RSP status write left MI.SP clear. BREAK raised
MI.SP with BROKE set. The ordinary-completion control set SIG2 and
MI.SP with BROKE clear. Both interrupt arms cleared on ACK and
stayed clear through drain. The resident instruction encoded
`340B61A3` and the copied word encoded `340B72C5`. The resident
register tag survived in the RSP HALT and ordinary-completion arms
on these boots. CPU HALT and BREAK left zero. All scored arms
executed the copied word and produced `72C5` in the controlled
replay. The calibration boots captured normal completion at
both `584` and `588`, and CPU HALT from `568` through `578`.
The individual stopped PCs are retained in the report. The
test scores PC stability through drain and the terminal PC of
the controlled replay.

| Checkpoint from SP release | #1106, Count | #1107, Count | Blocked minus drained, Count |
| --- | ---: | ---: | ---: |
| First HALT | 16,669–17,275 | 16,669–17,268 | -589 to +589 |
| First raw MI.SI | 80,027–80,484 | 79,977–80,505 | -394 to +392 |
| Successor active | 129,313–130,749 | 124,142–130,767 | -6,172 to +391 |
| DMA drained | 129,644–130,989 | 124,502–131,016 | -6,045 to +275 |
| Second raw MI.SI | 245,560–247,634 | 239,627–247,852 | -7,559 to +874 |

The ranges span observed CPU polling brackets. Signed paired
contrasts use the same writer and console boot. The suite scores
ordering and state. These Count ranges describe the tested ROM.

Pinned Mupen v24 reported `0x6A6A6A6A` in #1106 and
`0xEA6A6A6A` in #1107 on the exact ROM. The transfers had already drained
at the HALT request. The successor was never observed active, and
both RSP status-write arms left the copied tag. The observed
HALT/BROKE, raw SP IRQ and ACK matched. Its earliest sampled
idle observation differed by -113,774 to -107,009 Count from
hardware drain. Pinned ares v17 matched #1106 and reported
`0x80000000` in #1107. All four RSP/SI arms passed
with DPC already idle. The #1107 COPY16 setup failed, and the
observed drain bracket differed by -7,674 to -876 Count
from the hardware blocked mode. The native RAM receipts retain
the signed observations separately from each guest result.

The motivating same-ROM research snapshot was
`33339e99fd7a16424538efbad796e4e4c5d80b025d533cf032b0e2676e557ae3`,
recorded by `upper-q3903-y79-cursor-r29-r2-metadata-n64-01.json`.
The replay ROM SHA-256 was
`e36b111a9409b9675447c2c1037c33f7f483f7c53344c28982385bdef3210dfd`.
The live HALT writer and its ordering relative to the RDP block
were unobserved. The two authored status writes are explicit
test inputs.

- Boot 1 USB wire SHA-256 `b499d4eef6fb78f1b509ba5c5bec736d9e4195926cd7370594ab0e4f0bf9f0e1`. Text SHA-256 `c3ec207e41672dfa0a42099ed084b7f3757748888752594e9ef221a1d2b8bf8e`.
- Boot 2 USB wire SHA-256 `1f751eb1601b8021de3fc66c2afc0e7bef8cad8b70744ba23fb6978476ce0c8a`. Text SHA-256 `9fff950afa93b8b764ac262afec0774b090a2fbb0cdfa4791353a3fb7c759a34`.
- Mupen 1107 RAM packet SHA-256 `96fd33bc61e0d7d7f385ecf62aa45d0a33e20c5e94b1e5848aee97e404b7cc04`.
- ares 1107 RAM packet SHA-256 `18a5e48cc976496da66247aa5e5a7a2e59606214dbe3fa45593d64ecf5e92585`.

## COPY16 opcode 0D edge geometry

IDs 1102–1105 were built from revision `a4a3987` with the pinned
SDK. ROM SHA-256
`173acf729e23c2727bed08dacd5281c7152be63ecae5e0e8984b48ec7392baab`.
The NTSC N64 cold-booted with Expansion Pak, EverDrive-64 X7
volatile USB and four neutral controllers. The three stall arms
ran on separate boots. The healthy controls ran before the
straight Z-enabled arm. The 609-row startup breakdown is in
the retained USB records. IDs 306–308 and
1102–1105 were manual skips. ID 139 retained the usual X7 boot
difference. All nine corrected optical packets matched the USB reports.
[Standalone schedule](rdp.md#copy16-opcode-0d-and-edge-step)

The before-triangle FullSync, first marker, raw DP and ACK
worked independently in each arm. All cases reached the final
END. The empty, narrow straight and wide straight controls
retired the trailing marker and asserted MI.DP. The stepped
Z-off case held STATUS `0E0`, kept raw MI.DP clear, and left the
trailing marker, second row and leading guard at prefill at both
100 ms and one second. The observed first-row words stayed stable
between those samples. The two Z-enabled arms also withheld
retirement. With Z_COMPARE set, the straight arm changed its
first row and the steep arm left both rows at prefill. The
steep arm records first-row visibility separately. The steady
state and the fetch milestone are scored independently.

| ID | Arm | N64 terminal CURRENT, Count | N64 STATUS, IRQ Count | Mupen v24 STATUS, IRQ Count | ares v17 STATUS, IRQ Count |
| --- | --- | ---: | --- | --- | --- |
| 1102 | Empty | 80–270 | `080`, 346–378 | `080`, 0–105 | `080`, 525–565 |
| 1102 | Straight | 125–186 | `080`, 371–403 | `080`, 10–119 | `080`, 550–589 |
| 1102 | Wide straight | 123–185 | `080`, 631–663 | `080`, 10–118 | `080`, 1,799–1,839 |
| 1103 | Straight with Z_COMPARE | 79–244 | `0E0`, clear | `0A0`, clear | `0A0`, clear |
| 1104 | Stepped | 79–244 | `0E0`, clear | `080`, 0–105 | `080`, 573–610 |
| 1105 | Stepped with Z_COMPARE | 80–244 | `0E0`, clear | `0A0`, clear | `0A0`, clear |

Both pinned emulator renderers reached END and emitted a
FullSync in the stepped Z-off arm on the exact ROM. Both
changed the second row and painted the trailing marker. The
healthy controls retired on both. Mupen changed the leading
pixel guard on the two straight draws, while ares matched the
healthy control result. Both reported STATUS `0A0` on the Z-enabled stall arms. The N64 held
`0E0`. Pixel and guard failures are scored independently of
completion.

The motivating Z-off research cartridge SHA-256 is
`452671ccfcb8105b293476a71374cd3a6c793a17c2d0aad175c0efbec583f107`.
Its N64 packet SHA-256 is
`08c0829d70247836d816e2b39adbc30535aec9b47982499ebe66486f78423919`.
The same-ROM reports are
`cursor-copy-prefix-mupen-v24-01.json` (SHA-256
`b6e53d49ce66f13c34d4e37a1038fab07f51120eb0555adeae59678248efe6bb`)
and `cursor-copy-prefix-ares-v17-01.json` (SHA-256
`5f8062f86027ae5408c0086c32947146409886e8eadfd8480287371c72e28f66`).
They describe a different command stream and supply provenance
for the independent edge test.

Two additional cold boots on the earlier scoring build
`c8bec210a8377e0e7f8701d6510e140225d82dc97fc3dfda83c8f67064863730`
also reproduced the stepped Z-off stall. Their raw packets and the
earlier stepped Z-enabled first-row capture are retained with the
qualification.

The calibrated addresses of the paced scanout and DMA area are
retained in this ROM. The calibration link placed them elsewhere
and exposed #378 timing and a #1025 polling outlier. The
qualification retained their original score limits.

The boot batch before selecting 1104 exceeded the existing
#1025 tight-poll window. Targeted `RUN 1025` on the same
ROM and console passed before the COPY16 run. The startup
outlier remains visible in the raw reports.

- 1102 USB wire SHA-256 `5452e400bf3580e69f2691d6777966912b2a0a7086c4f72803068694ec41a2f2`. Text SHA-256 `ccc87e6c18312d49d0ded1fc64e542275477380b0dbff962ee01bdd9f4a4ce02`.
- 1104 USB wire SHA-256 `7e3346cede66692f473d3fc7ebde48ece144613945f5d03ca60c4f83669f09cd`. Text SHA-256 `2fec1a94b0a92a3eb0399a87dac8de2ac5941b00c6d5defbb4e42f51df50d3f4`.
- 1105 USB wire SHA-256 `66a5067cccf442d20f2a7f474ee2b6d396ab93d18cb9f865dfe2bf6ff06f87fd`. Text SHA-256 `6eb84517a9dcb6735fe0ab1cdfce0ae7e85a3d1d01854dff0943acd95dd4e8b8`.
- Mupen 1104 RAM packet SHA-256 `03da290f7447e0dab79b15eed2b3ef6425089599a3b1b9bbf20817c58051bef3`.
- ares 1104 RAM packet SHA-256 `97c524bc32fc1a9df2fb76992ff656848bfc21250483ec94968c80da14e10ae1`.

## SIG2-clear BREAK with a graphics completion pending

ID 1101 was built from revision `0621169` with the pinned SDK.
ROM SHA-256
`9d3ecfd778db15535a0ab44fbb4903f01a5169f6aad548c1a3a5f0fcc2785c8b`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
twice from volatile USB with four neutral controllers. Each
605-row batch recorded 226 exact matches, 143 timings in range,
231 observations and one expected breakpoint. IDs 306–308 were
intentionally skipped. ID 139 retained the EverDrive boot
difference. Both startup batches and targeted runs of
`1101`, `297`, and `389` matched. All six corrected optical packets matched the USB reports.
[Standalone schedule](rsp.md#sig2-clear-break-with-a-graphics-completion-pending)

At the first audio release the prior FullSync was frozen with
DPC STATUS `0E2` and raw MI.DP clear. The CPU unfroze it and
cleared its raw DP before the first SP. The first audio and
graphics notifications each reported SP_STATUS `243` and were
acknowledged independently. The final audio BREAK reported
`043` with raw MI.SP when INTR_BREAK was enabled. ACK cleared
MI.SP while preserving HALT and BROKE. With INTR_BREAK disabled,
it reached the same post-BREAK PC with STATUS `003` and MI.SP
stayed clear.

Across eight samples per arm, CURRENT already equaled the
graphics END at final audio release and at BREAK. Both
outstanding arms recorded DPC STATUS `060` or `068` before
release and `068` at BREAK, with command work pending and
DMA_BUSY clear. The drained arm recorded `080`
after acknowledging the later DP. Each list reached its own
terminal cursor and the later fill markers matched. The
command-bus snapshots and the raw retirement times are
separate observations. Both targeted reruns recorded a longer
outstanding-arm retirement sample (368,184–368,334 and
391,522–391,689 Count). The range includes both. The guest
checks order and device state and reports the Count brackets.
The old DP lower bound includes the audio release write bracket.
The CPU unfreezes the command pipe only after release.

| Arm | First audio release to old DP, Count | Final audio release to BREAK witness, Count | Graphics SP to later DP, Count | BREAK witness to later DP, Count |
| --- | ---: | ---: | ---: | ---: |
| Outstanding | -4 to +246 | 3,056–3,130 | +266,911 to +391,689 | +263,221 to +387,830 |
| Drained | +36 to +66 | 3,058–3,096 | +266,781 to +275,711 | -3,409 to -3,294 |
| Outstanding, IRQ disabled | -4 to +81 | 3,027–3,125 | +266,809 to +278,664 | +263,400 to +275,164 |

Selected Mupen v23 returned `DIFFERENT 0x1A121A` on the same
ROM. It captured both old MI.DP and first audio MI.SP in one
sample, then both later MI.DP and graphics MI.SP in one sample.
In each case DP ACK preserved the pending SP bit. At the final
audio launch, DPC was already idle in every arm. The enabled
and disabled BREAK witnesses still matched their expected PC,
status and SP IRQ state. Its outstanding-arm sampled later
DP-minus-graphics-SP bracket was -139 to +139 Count.
The conservative native-minus-N64 interval is -391,828 to -266,772 Count.

The six-VI game diagnostic used the same cartridge and q3906
endpoint on hardware and selected Mupen v23. Hardware handled an
old DP, normal audio SP and normal graphics SP before the
SIG2-clear BREAK with the later graphics job still awaiting DP.
The captured later audio-list storage had been reused at freeze.
The standalone guest schedules its own list and probes device
state and raw IRQ order. The game timestamps describe kernel
service and remain provenance.

Game diagnostic ROM SHA-256
`7c7521c3feb32afb22f064eebc0896159bf3b1cc0777aae9cbdfe5acb8b55e96`.
`upper-q3903-y79-cursor-bias-addi-six-vi-n64-01.json` SHA-256
`0ae70e964b1ad44be1c161b1cd48c1ff00764e63941b5fd01f3a0e022637f10c`.
`upper-q3903-y79-cursor-bias-addi-six-vi-mupen-01.json` SHA-256
`eea92a1075a2d16c906039d7ca04d80827a9948600cb47fc6d9884cd505876b2`.

First USB wire SHA-256 `f7dfbe1f55b1f3e2fccd901a3da03dac3083814001e9aa65a0f30720f8ea1edb`.
First USB text SHA-256 `6dfaf21fb99a2b472d1eee708cb072c38860ace9f214ffbbab0276e74e4451c3`.
Holdout USB wire SHA-256 `7734450f09e6c0b02a310d5b877b9a41e10199cde48abbb7e15855ea0048de16`.
Holdout USB text SHA-256 `174c296a3874ba554f8c111507345b56d21daff46ec67ca35adcbc3c75a67522`.
Mupen RAM packet SHA-256 `32214aa3a224b116319987fb3ad2aa1b442bfc8cb22e4446f77ce2c7bda740e2`.

## RDP texture-load completion

ID 1100 was built from revision `199e98d` with the pinned SDK.
ROM SHA-256
`93be32c422c566f6649274c99fe1a4b08c372dc5ac4a4404297d15b30dd491b2`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
twice from volatile USB with four neutral controllers. Each
604-row startup batch recorded 225 exact matches, 143 timings in
range, 231 observations and one expected breakpoint. IDs 306–308
were intentionally skipped and ID 139 retained the EverDrive boot
difference. Both targeted `RUN 1100` reruns passed. All six
corrected optical packets matched the USB reports.
[Standalone schedule](rdp.md#texture-load-completion)

The two arm orderings in each startup and rerun give eight timing
samples per matrix cell. Every arm reached its offered END, raised
and acknowledged MI.DP, and retained the source and color guards.
The changed-source NOP control copied the primed texels. The
LoadBlock control copied the new texels at the same source address.
The initial calibration link moved the paced-RDP buffers and ID 378
went outside its existing range. The qualification link restores
the paced scanout and DMA area addresses. ID 378 passed both boots
with its original limits.

The table gives signed conservative bounds in CP0 Count based on
the raw DP brackets. The base and COPY lists contain the same
number of command qwords at each repetition count.

| Bytes | Reps | LoadSync − NOP, no draw | LoadSync − NOP, COPY | LoadBlock − LoadSync, no draw | LoadBlock − LoadSync, COPY |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 128 | 1 | -93 to +88 | -65 to +251 | -10 to +125 | -10 to +122 |
| 128 | 16 | +106 to +363 | +206 to +351 | +774 to +976 | +737 to +944 |
| 512 | 1 | -67 to +126 | -67 to +121 | +58 to +292 | +102 to +246 |
| 512 | 16 | +208 to +353 | +195 to +352 | +2,644 to +3,001 | +2,638 to +2,962 |
| 2,048 | 1 | -66 to +124 | -67 to +135 | +557 to +810 | +557 to +742 |
| 2,048 | 16 | +165 to +360 | +198 to +349 | +10,487 to +11,006 | +10,473 to +11,017 |

For the long no-draw LoadBlock arm, END was accepted by +124
Count, CURRENT reached END at +4,742 to +5,041, and raw MI.DP
arrived at +10,970 to +11,425. Those observations bound different
events. The DPC TMEM counter advanced by 13,504–14,042 between
the surrounding samples. COPY minus no draw overlapped zero at
16 repetitions across all three operations and all load sizes.
The scored no-draw LoadBlock-minus-LoadSync midpoint was
10,585–10,937 Count across the four launches, inside the
9,600–12,000 acceptance window.

On the exact ROM, ares v16 and Mupen v23 passed the data and
terminal-state checks and both scored 0 Count for the long
no-draw contrast. Signed native-minus-physical interval residuals
for that contrast were -11,156 to -10,337 Count on ares
and -11,087 to -10,406 Count on Mupen.
The archived comparison retains the separate COPY tail and
LoadSync deltas and the 512-byte holdout.

The q1701 scene observer motivated the isolation of texture
traffic from framebuffer activity. Its terminal graphics-SP
sample and kernel-DP timestamp measure a different schedule.
The B3956 parked scene remains a separate renderer control. A
fresh v16 replay of its pinned cartridge
`a98ca73d7cae1770a319b2f89d408f0b346794af5bf02e6f64e11431127e5039`
was within 4.80% of the physical Count on all 14 arms, with the
two established flat-opaque color differences. The earlier sealed
pause-scene stage measured within 4.4%.
Research receipts `cursor-q1701-scene-preemption-n64-01.json`
and `reference-pause-pi-order-01.json`.

First USB wire SHA-256 `77a053e99620b86f51d8b0bc13fbc5122c582f29ac9533b1db28d27b69276cbd`.
First USB text SHA-256 `30bdfb057f8f389821a6d585b071362fdd43ab16573eeab81f7ed7906d35bd12`.
Holdout USB wire SHA-256 `a6fba507ae0fe3799cd97d9405b9fd192e0fd8c3ea8ec254a1a5b82bee130acc`.
Holdout USB text SHA-256 `87c81cc0e30337d67d8cea07a5c50b2702fc0f13f966fabb3839bd54d181ed41`.
Ares RAM packet SHA-256 `a1fb04201c4f5f5ad12ea1ebf279bc8f5a6925fdaaefe79748e51d72f576b68a`.
Mupen RAM packet SHA-256 `0ce12fdcbbf197343d7764041c8c7edc13420d38a5bd3368fd421833ce6f0402`.
B3956 v16 packet SHA-256 `e02338dce9cf19531934be7d120b894d66e6217b254d84c029d0212213aafaf0`.

## Queued START and END behind a wrapped range

ID 309 was built from revision `4dfd1c9` with the pinned SDK.
ROM SHA-256
`a5c9831bcdf3b54cd8e2e6d47c674fbaaaa20d0326f19746b1e560e8e433c24c`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
twice from volatile USB with four neutral controllers. Both
603-row batches recorded 225 exact matches, 142 in-range timings,
231 observations and one expected breakpoint. IDs 306–308 were
intentionally skipped. ID 139 retained the EverDrive boot result.
Both startup batches and the targeted `RUN 309` and `RUN 305`
round trips matched. The three corrected optical packets matched USB on each boot.
[Standalone schedule](rdp.md#queued-start-and-end-behind-a-wrapped-range)

The prior DP and SP BREAK each asserted and cleared independently
before the wrapped list ran. SP reached PC `770` with STATUS
`043` and kept that status across ACK. Frozen CURRENT was
`0000F0` before and after the high START and END offers.
START_VALID set first, followed by END_VALID in the two-write arms.
The table combines both launches of each arm on each boot.
The FullSync rows held the shown tuple through raw MI.DP, ACK
and the terminal sample. The NOP row entered the queued range
and painted its marker with raw MI.DP clear. Each arm verified
the final marker, guard and a separate cleanup FullSync, then
restored the low page.

| Arm | Terminal START/END/CURRENT/STATUS | START to END, Count | Unfreeze to raw DP, Count | Mupen minus N64, Count |
| --- | --- | ---: | ---: | ---: |
| FullSync, START+END | `000380/0003C0/000140/740` | 139–148 | 119–190 | -190 to -24 |
| NOP, START+END | `000380/0003C0/0003C0/0A8` | 95–104 | None | — |
| FullSync, START only | `000380/000340/000140/540` | — | 143–170 | -170 to -95 |

Selected Mupen v23 returned `DIFFERENT 0x040404` on the exact ROM.
Its frozen CURRENT stayed at `FFFFF8` during the high offers in
all three arms. After unfreeze the raw/ACK/terminal tuples, SP
BREAK and marker checks matched. The raw DP brackets were 0–95
Count with both writes and 0–48 with START only. The signed
bounds above subtract the full measured console bracket from the
emulator bracket. The raw captures retain all MI bits. The guest
scores MI.SP and MI.DP independently of MI.VI.

The cursor-r29-r2 six-VI witness motivated the paired queue
offers. The standalone guest uses its own command words and
bounded low-RAM ranges. The game receipt
`upper-q3903-y79-cursor-r29-r2-six-vi-n64-02.json` has SHA-256
`43f7e6901285b2bfd3f5081877e06843886fe2f9fad0f10f78158b984d998160`.

First USB wire SHA-256 `2e7c748f0a17ea3483e2cc08bdf427602490ee67cf210db9e4ff7b143ec25055`.
First USB text SHA-256 `2285897fb4af23be4310daa04a4ca0b9e408cf234aa3edceae1501d437f56bbe`.
Holdout USB wire SHA-256 `3fc5ad5478532643f2538dda776fda55e5b1e8f52749129941dd66673338204a`.
Holdout USB text SHA-256 `8bd4e18869461703575de7d1053340c705cd5b3b2a795cb5326ed5e56e3937e0`.
Mupen RAM packet SHA-256 `2f9fb3ae7821ed269d78ae8bdd6fc92019704006f7d886f7eebd8bdb70f58b54`.

## Healthy COPY32 rectangle and fresh START

IDs 307 and 308 were built from revision `d1a7589` with the
pinned SDK. ROM SHA-256
`213245f7025d36dcd134d8c7f422aaf8eb1036f77c24294927389344a2060e3c`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB with four neutral controllers. Both 602-row
batches recorded 224 exact matches, 142 in-range timings, 231
observations and one expected breakpoint. IDs 306–308 were
intentionally skipped in the batches, and ID 139 retained its
EverDrive boot result. The three corrected optical packets
matched USB on the first boot. The holdout returned blank OBS
frames and its USB report verified independently. Both boots
passed `RUN 307` and `RUN 308`, then passed `RUN 306` last.
[Standalone schedule and byte masks](rdp.md#standalone-copy32-rectangle-and-fresh-start)

The aligned case wrote zero to x=0 and x=1. The shifted,
patterned case wrote `00000000 42C6A55A 00000000 00000000`
at x=2–5. The remaining sampled words and guards retained
`18181818`. Both patterns painted the following marker and
raised raw MI.DP with CURRENT and END equal and STATUS `080`.
After the acknowledge, a separately addressed START latched
with STATUS `480` and CURRENT still at the first END. Only
granting the new END let CURRENT drain, the fresh marker
paint and MI.DP assert again.

| ID | Rectangle MI.DP, Count | Fresh range MI.DP, Count |
| --- | ---: | ---: |
| 307 | 323–342 | 215–237 |
| 308 | 323–343 | 213–267 |

Selected Mupen v23 ran each case through the ordinary menu in
its own boot on the exact ROM. It left the sampled rectangle
words at prefill, painted the following marker and raised the
first raw MI.DP at 19–27 Count. It acknowledged that event
and latched the fresh START. After the fresh END write,
CURRENT stopped at the new base with STATUS `0A8`. The fresh marker stayed at
prefill and raw MI.DP remained clear through 10 ms. Both runs
reported `DIFFERENT 0xC4`. The bitmap separates the rectangle words,
the new FullSync and the new marker.

The motivating matched calibration ROM was
`5a0b8039787962ebd381a5cd30e74ea2fdfe53e880b40dae2b8bad73977b6563`.
Its Mupen active-menu receipt
`accu64-306-right16-mupen-active-01.json` has SHA-256
`5421acc201316c92113f4871a433faf5edeb025c735b8487eb5643c0603fdb2a`.

First USB wire SHA-256 `408cecd980bce181cf97e6070f48a0150c5d34aee17f90478ae7b6912c1ab8f0`.
First USB text SHA-256 `f7a9457077b9a18109340ea72eaef65ebcb0cf7aae896e41ffd4e7fac8dc63e6`.
Holdout USB wire SHA-256 `8e506860cd431b0902fb9962139a6f2de9201c09bbf89e13be13478549e74538`.
Holdout USB text SHA-256 `c7b04cd26dbf344b09baf0092a55b059449413de8e3de45677eb148c668534d7`.
Mupen ID 307 RAM packet SHA-256 `e9f7613da4b011466ad697ea483112210ce6edbb58e0c95faa86210b02455581`.
Mupen ID 308 RAM packet SHA-256 `d1cae20f657e9dc2c613cf2d743fff087a51b6127afe25457a1e62e49198a286`.

## One-entry VI queue across graphics receive

The ID 380 extension was built from revision `92f18df` with the
pinned SDK. ROM SHA-256
`4f76afe43474b76a5f42c8ce92b1abcdfae8e44a20995278d598db9a16dd8b80`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB with four neutral controllers. Both 600-row
batches recorded 224 exact matches, 142 in-range timings, 231
observations, one expected breakpoint and the manual-only #306
skip. ID 139 retained the usual EverDrive boot difference.
ID 380 passed both startup batches and both targeted `RUN 380`
runs. The three corrected optical packets matched USB on each boot.
[Standalone schedule](rdp.md#one-entry-vi-queue-across-graphics-receive)

Each arm contributed 12 trials across the two boots. The table
gives elapsed Count and signed slack, with the two edges of each
bracket retained. The graphics wait runs from entry to the upper
receive bound.

| Arm | Graphics wait | Raw VI − receive | Handler − receive | Raw VI − consume | Handlers in wait | Next token |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Early | 8,904 to 10,388 | +4,088 to +5,724 | +4,379 to +5,916 | +928 to +2,591 | 0 | 2 |
| Inside wait | 8,951 to 10,413 | -4,786 to -3,201 | -4,501 to -3,009 | -7,923 to -6,322 | 1 | 3 |
| Receive boundary | 8,987 to 10,423 | +885 to +2,361 | +1,078 to +2,553 | -2,258 to -770 | 0 | 3 |

All arms started with token 1 and independently verified the fill,
terminal DPC CURRENT, raw DP, DP acknowledge and software graphics
post. END to raw MI.DP was 10,147 to 10,354 Count at startup and
8,876 to 9,024 on targeted reruns. The receive-boundary arm
returned at VI halfline 0 ahead of the raw deadline by
+885 to +1,047 Count at startup and
+2,259 to +2,361 Count on reruns. Token 1 stayed
in the slot across return and the second VI handler. That handler
dropped token 2, and token 3 posted after the consumer removed
token 1. The inside-wait arm had the same queue outcome with the
drop already observed at graphics return. The early arm accepted
token 2.

Pinned Mupen v23 on the exact ROM posted token 2 in all nine
new trials. Its boundary arm returned +11,196 to +11,310
Count before raw VI and removed token 1 before the handler. Pinned
ares v15 skipped ID 380 at its setup check in the full batch.
The Mupen run also reports the earlier #380 arms independently.

An earlier calibration ROM with closer submission phases put the
startup boundary receive after raw VI. Its targeted rerun landed
before VI. The final schedule covers both measured completion
bands with the same 3,100-Count post-receive work.

The cursor-movie q1701 observer motivated this case. The game
returned from its long graphics receive with zero handled VIs and
a full one-entry vblank mailbox. These Accu64 windows come from
the guest's own short RDP list and paced post-receive work.
Research note `cursor-q1701-scene-preemption.md`.

First USB wire SHA-256 `767221e9a5d3c68a5caf68b4e17df4929e058a1aad1602bd35ed557e8df238d4`.
First USB text SHA-256 `e36d67a89983526e9c4320394f26ac3e7d937a011705908a7adbf1739aa321d5`.
Holdout USB wire SHA-256 `e17455bbc3d5d69e2fcbe2402ebcb11eec3cf48754b2336096534c1a404e6021`.
Holdout USB text SHA-256 `68f7ef0a709068f82bb0d333efa41d6e2c7644ba7a932165cb2c8f72040ce9df`.
Mupen RAM packet SHA-256 `07b345a24bbdd4f7bc26c14730ea668f1401865837c0a1cbce207460ff94250a`.
ares RAM packet SHA-256 `f17f3f9075a081e40efe9b74fd4358dd3e1f010a4f75c94c8d42e3adbf3da01e`.

## Same-address RSP branch during maximal IMEM DMA

ID 399 was built from revision `334340c` with the pinned SDK.
ROM SHA-256
`a3a0e5c8d0d59764a43dff50822b2701f8834b7598cb3075dca29bc26befed4a`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB with four neutral controllers. The first and
confirmation 600-row batches recorded 224 exact matches, 142
in-range timings, 231 observations, one expected breakpoint
and the manual-only #306 skip. ID 139 retained the usual EverDrive boot difference.
ID 399 passed at startup and on a separate `RUN 399` on all
three boots. The qualification optical packets matched USB on
each boot.
[Standalone schedule](rsp.md#same-address-branch-during-wrapping-imem-dma)

Each placement produced 18 verified triples per DMA state
across the three boots. The following are the outer bounds of the
signed per-trial brackets and RSP-side payload differences.

| BNE PC | DMA | Taken − untaken Count | Taken − untaken bytes | Redirect − taken Count | Redirect − taken bytes |
| --- | --- | ---: | ---: | ---: | ---: |
| `560` | idle | +1,406 to +1,645 | — | -110 to +109 | — |
| `560` | active | +1,429 to +2,124 | +13,464 to +17,312 | -203 to +300 | +0 to +896 |
| `564` | idle | +1,428 to +1,644 | — | -109 to +108 | — |
| `564` | active | +1,235 to +1,933 | +11,288 to +15,416 | -204 to +109 | -896 to -256 |

Both same-address pairs use the identical BNE word and fetch the
same delay-slot and target addresses. The RSP reported the same
target tag for those arms and the alternate tag for true
redirects. Untaken silicon cursor samples covered 555,048 to 580,040
bytes. In-flight source cursors were bracketed by BUSY on both
sides, the CPU's sparse source/local snapshots enclosed the RSP
operand, and all runs verified the terminal IMEM payload and ACK.

| Exact-ROM run | Active taken − untaken Count | Active taken − untaken bytes | Untaken payload bytes | Active redirect − taken bytes |
| --- | ---: | ---: | ---: | ---: |
| Sealed ares v15 | +4,111 to +4,337 | +29,184 | 261,888 | +0 |
| Opt-in ares 60-clock | +7,568 to +7,791 | +65,536 | 589,312 to 589,440 | +0 |

Both ares runs completed and matched the DMA-idle Count bands.
Their active same-address Count and payload contrasts exceeded
the silicon bands. The opt-in read service trial kept its
external DMA rule separate from the sealed build. Selected
Mupen v23 completed the full 1,048,576-byte read by the RSP
cursor sample. In all its trials MI.SP was already pending at
the first CPU poll, leaving the signed completion brackets
and in-flight contrasts unobserved.

The middle boot recorded one #394 first-queue snapshot with
SP_STATUS `044`, missing DMA_FULL in that sample. The RSP's
own after-offer FULL witness was 1 and the rest of that test
completed. The startup #394 result was `DIFFERENT 0x4`.
The first and confirmation boots passed #394, and all three
passed #399. The middle capture keeps the discrepancy.

The same-address comparison demonstrates a taken-branch effect
with the tested instruction footprint held fixed. The measured
increment from changing the target is small on this schedule.
This case uses more iterations and a different loop body than
ID 398.

First USB wire SHA-256 `ad0f5394303e21ca5f6f1d8e40d65a3a202f3e7ed6a0b710847757b1bec11314`.
First USB text SHA-256 `abc1ff1ccfbcc7d2dffa0e7f2af0b2cc674e2f5874e1f9710d53d45a268e0bf5`.
Holdout USB wire SHA-256 `8f68afd8485a7bf2c14fca4d267dbdd7e47a0732958a6980e91ece0f54477d93`.
Holdout USB text SHA-256 `c88895911cf6e88ac2a99c35b817d1c801ea57545ac7e3262eb8e81f5ab5e34e`.
Confirmation USB wire SHA-256 `b54ece9a60997febc636d7da0b643439c2ca6df9bd65bd33256681783922ca38`.
Confirmation USB text SHA-256 `9ca9f659240daf7c7b9fc1d24d4fc7ed3312b7e0204574245dfcbff582a45bbc`.
Sealed ares RAM packet SHA-256 `8645c6ede01df8bb2825a7dc2448af0dbff00ea0c1d8c9c72c2e8e594bc4e89e`.
Opt-in ares RAM packet SHA-256 `6ae173470590de3237be78d2ddffd554258807745b303d6f95dae23fb2ea5229`.
Mupen RAM packet SHA-256 `f2a559956e7b2515927ace2343fe87482c753bd13c2f6e2ed5bbf2c75f52bb63`.

## Covered COPY16 triangle before FullSync

ID 306 was built from revision `951ae9e` with the pinned SDK.
ROM SHA-256
`9c8949ac3d82bff85bb145cf4c3ab14b93589aa176ff03197d19114d68f5380b`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB with four neutral controllers. The 599-row
batch recorded 223 exact matches, 142 in-range timings, 231
observations, one expected breakpoint and one intentional
manual-only skip. ID 139 retained the usual EverDrive boot
difference. Both cold boots passed the targeted `RUN 306`.
All three optical packets matched their USB generations on
both boots.
[Standalone schedule](rdp.md#covered-copy-triangle-and-fullsync-stall)

The pre-triangle FullSync, COPY16 rectangle, one-cycle triangle
and zero-span COPY16 controls all raised fresh MI.DP. The three
post-primitive controls reached END and painted the independent
later marker. Across the two boots the rectangle, one-cycle
and zero-span controls first saw MI.DP at +444–499, +476–477
and +422 Count respectively. With the covered triangle, both
earlier markers
painted, the sample changed from `18181818` to `B5B5B5B5`,
and the later marker kept `18181818`. DPC_CURRENT reached END
(`START+0x1A8`) and DPC_STATUS held `0x0E0` with MI.DP clear
at 100 ms and one second.

Both selected emulators passed the controls on the same ROM.
On the covered arm they reached END with status `0x080`,
painted the later marker and raised MI.DP. Mupen v23 first saw
MI.DP at +29 Count and ares v15 at +485 Count. Each returned
`DIFFERENT 0x81C`. These timings are guest observations.

The exploratory narrow left-major triangle and edge-only COPY16
variant both raised MI.DP on hardware. The latter also painted
its later marker. A separate exploratory COPY32 rectangle
reached END and raised MI.DP on hardware and both selected
emulators. Both emulators subsequently failed the next
pre-triangle FullSync in that setup. The qualified test uses
a COPY16 rectangle so all machines reach the covered arm.

First USB wire SHA-256 `7e05903c9ae7212d9230523eb8c04e54b1c85769308b1315f3de1562262c2d5a`.
First USB text SHA-256 `f7ab5a556df124270ddfaff61229310aa2763228b1e6697b515ffcd5522d74c6`.
Holdout USB wire SHA-256 `3c02a2c08c4f96283d339e21b08ae830fb5b0d102dad5b21bb60ddf5987570ef`.
Holdout USB text SHA-256 `0fc87845aaa43b4a3f819df793e683a12e31eec4a41d10f811b4a76a9bfbb536`.
ares RAM packet SHA-256 `a189134e47e2a40c278426389f00103efcb81006393aa84aed2b408f1f1cea4a`.
Mupen RAM packet SHA-256 `c0532176d017f0235934da81f5aa68b8e3180180edcf9ece37888c3f0397ce62`.

## Second FullSync across the 24-bit RDP wrap

ID 305 was built from revision `68137d0` with the pinned SDK.
ROM SHA-256
`b11cec891f3cdfa9da5deeb07f229235dbdec9c7a57e706e31839afb30ba28e1`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB with four neutral controllers. The 598-row
batch had 223 exact matches, 142 in-range timings,
231 observations and one expected breakpoint. ID 139 retained
the known EverDrive boot difference. The targeted `RUN 305`
passed on both cold boots. The first boot returned blank OBS
frames. All three optical packets on the second boot matched
their USB generations.
[Standalone schedule](rdp.md#wrapped-low-rdram-fullsync)

The hardware observed the first DP and its explicit ACK in each
arm. It advanced into the low range with FREEZE set and the raw
DP bit clear. The pending START survived a duplicate offer and
remained pending while CURRENT reached the bounded END `000240`.
Both arms painted the same marker with the guard intact. Only the
masked FullSync raised a second raw MI.DP. The RSP was running at
that sample, with MI.SP and BROKE clear. The cleanup grant
completed independently, and the guest verified all saved low-RAM
words after restoring them.

| Machine | Second DP after unfreeze, Count | FullSync terminal STATUS | NOP terminal STATUS | NOP pixel |
| --- | ---: | ---: | ---: | ---: |
| N64 | 256–270 | `480` | `4A8` | `9C679C67` |
| Sealed Mupen v23 | 28–128 | `480` | `4A8` | `9C679C67` |
| Sealed ares v15 | 38–150 | `480` | `4A8` | `12341234` |

The Count brackets bound the CPU's observations. The NOP control
kept MI.DP clear through its full observation window on all three
machines. Mupen matched the test. At the frozen checkpoint Mupen
read CURRENT `FFFFF8`, ares read zero, and hardware read a positive
low cursor. Ares retained the initial pixel in the NOP arm and
returned `DIFFERENT 0x1000`. Both reference runs reproduced the
independent DP and pending START sequence on this synthetic schedule.

An independent calibration cold boot reproduced both cursor
endpoints, both fills and the IRQ only in the FullSync arm
(281–318 Count). It exposed the running SP_PC readback
of zero on hardware. The qualification build uses SP_STATUS and
raw MI.SP to check that the RSP stays active, with SP_PC preserved
in the trace. After the CPU halted the loop, the hardware read
its loop PCs at `760` or `764`.

Qualified USB wire SHA-256 `d1aa225f9e6513a28fdefe8dd800c7618c4fc76ae5316772821d7c0befbaf7aa`.
Qualified USB text SHA-256 `0a98f59d1180fdde711373c9632ae4960ae73fe1dd5c8095e5918137166c62af`.
Holdout USB wire SHA-256 `0f1f7f15d091457475ace45388dd0b5cdbf9b517ea3a8c16756024892d4268db`.
Calibration ROM SHA-256 `79269b6aa729d665806526f7ea6e9043efed9f2c48c8c9a3a5be74f3124349d4`.
Calibration USB wire SHA-256 `05c7fe328f0c625a349e82679d6c64cc4c169a20b4951bf75b4c905a6b753a5b`.
ares RAM packet SHA-256 `a6eda456b112e49cb2cd496e9da37a562d3845d32942aed038f838a49efbb77b`.
Mupen RAM packet SHA-256 `97e7bb3c33b5bddb2204c8ef28cb13730952ecb3efe6b45e6c23e7d4fd00c622`.

## RSP retirement during the ID 396 wrapping transfer

ID 398 was built from revision `54d619d` with the pinned SDK.
ROM SHA-256
`c461d35cdb8b490c7939003d958e127d9036f3666c620e5054b37306cffdd2b0`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted the
ROM from volatile USB with four neutral controllers. The 597-row
batch had 222 exact matches, 142 in-range timings,
231 observations and one expected breakpoint. The known EverDrive
difference at 139 was the sole exception. The targeted `RUN 398`
also passed. All three corrected optical packets matched their USB generations.
[Matched RSP schedule](rsp.md#retirement-under-the-id-396-imem-transfer)

The 36 fresh trials from the batch and targeted rerun released
at VI half-line 192, 14–63 Count after line detection. Source bases
were `33CB70`, `387FE0`, matched within each comparison. The shared primary
start witness read a raw offset of 0 bytes from the source.
The idle CPU release checkpoint saw HALT and BUSY together with
20,864–21,120 primary payload bytes already transferred. That observation
uses the idle arm's initial RSP cursor and the CPU cursor at release.

| Machine | Taken offer bytes | Straight-line offer bytes | Idle offer bytes | Taken minus straight, poll | Taken minus straight, wait |
| --- | ---: | ---: | ---: | ---: | ---: |
| N64 | 25,792–26,960 | 23,480–24,784 | 21,376–21,704 | +1,928–+2,312 | +1,928–+2,312 |
| Sealed ares v15 | 14,464 | 10,880 | 16,384–16,640 | +3,584 | +3,584 |
| ares 60-clock | 32,640 | 24,448 | 20,480–20,736 | +8,192 | +8,192 |

The signed wait-minus-poll offer observations were 0 to +128
bytes for the taken loop, 0 to +128 for the straight stream and
−312 to −256 for the halted control. The idle release uses
two MMIO reads and the release write in both observer arms.
The two independent earlier calibration ROMs yielded +1,928–+2,440
bytes for taken minus straight. The assertion covers +1,024 to
+3,328 bytes with the two observer cadences scored independently.

| Machine | Taken FULL bracket | Straight FULL bracket | Idle FULL bracket | Primary promotion | Successor drain upper edges | Payload bytes per Count |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| N64 | 9,158–9,373 | 8,916–9,106 | 8,528–8,718 | 129,007–130,142 | 129,339–130,430 | 8.35–8.63 |
| Sealed ares v15 | 8,264–8,368 | 7,720–7,823 | 8,524–8,668 | 159,727–159,859 | 160,013–160,094 | 6.76–6.89 |
| ares 60-clock | 9,979–10,049 | 9,030–9,100 | 8,524–8,667 | 129,012–129,142 | 129,289–129,370 | 8.45–8.61 |

FULL entries use early polling with a previous clear observation.
The Count-only observer first checks FULL after +12,000. The rate
uses both raw primary cursor brackets near +32,768 and +65,536.
The brackets describe CPU observations, and the RSP operand shows
the source cursor immediately before WR_LEN.

The scoped 60-master-clock ares frontend relink brings the
middle-of-transfer rate into the physical band. Its straight-line
offer also falls inside the physical band. Its taken offer remains
+5,680 to +6,848 bytes above the physical samples, and its taken
FULL bracket starts 606 Count after the latest physical upper edge.
The taken schedule includes both the BNE and its 255 redirects.
The patched and selected builds retain the same results for 393
and 394 and the same raw 394 trace. Sealed Mupen v23 reports
DIFFERENT `0x7CE38` with terminal incoming cursors at the offer.
The FIFO and middle-of-transfer rate witnesses are unobserved.

The calibration link moved the paced FullSync buffers and put
ID 378 outside its qualified band. Moving the inactive DMEM backup
to the late BSS restored the paced buffers and refill code to their
previous addresses. The final hardware batch passed those controls.

Qualification USB wire SHA-256 `5a9c1ee1c779a31160d8bd9e126093662fa6fab480bbd61686219210bee8aa0d`.
Qualification USB text SHA-256 `f44e072db5251292c306911cc147fa7c6f5950ca7cd830fe62a69a43b7b8cf16`.
Selected ares RAM packet SHA-256 `1c227f2982b55d2ad8a12b5d46351079b540865c3bf3dce3493a14938ac8eccb`.
Scoped 60-clock ares RAM packet SHA-256 `25d57e308414a23e6ffcf3188140b1cd03fa19e03e743369108c8f1cd1fe3aeb`.
Sealed Mupen RAM packet SHA-256 `5aa87e32597c687cc2ae5166409485993d722017842ba333f28dace823d2cad3`.

## Same-slot scalar fetch during wrapping IMEM DMA

ID 397 was qualified from revision `805eece` with the pinned SDK.
ROM SHA-256
`08513a70136dd9b7f447e99f53e4270ff6ebce5ff356acae6372da8e444649d0`.
Two cold volatile USB boots on the NTSC N64 with Expansion Pak
and EverDrive-64 X7 used four neutral controllers. Both 596-row
batches had 221 exact matches, 142 in-range timings,
231 observations and one expected breakpoint. The known EverDrive
difference at 139 was the sole exception. Both targeted `RUN 397`
reruns passed. All three corrected optical packets matched USB.
[Standalone schedule](rsp.md#adjacent-scalar-producers-at-one-imem-boundary)

The table covers 84 fresh physical trials, 12 per cursor target.
All fetches used the same local PCs `7FC` and `800`. Cursor
intervals combine the RSP readings on either side of the call and
are raw source offsets within the first row. Pairs are hexadecimal.

| Target | N64 cursor bracket | N64 operand pairs | Sealed ares v15 operand pairs |
| --- | --- | --- | --- |
| `580` | `5E0–860` | `10/40` | `10/40` |
| `680` | `6E0–9E0` | `10/40`, `20/80` | `20/80` |
| `700` | `760–9E0` | `10/40`, `20/80` | `20/80` |
| `780` | `7E0–AE0` | `20/80` | `20/80` |
| `800` | `860–AE0` | `20/80` | `20/80` |
| `880` | `8E0–B60` | `20/80` | `20/80` |
| `980` | `9E0–C60` | `20/80` | `20/80` |

On the earlier layout pilot, one resident pair was bracketed by equal
cursor offsets of `860`, beyond both nominal instruction offsets.
The cursor and the fetched operands are independent observations.
The two end controls and each operand's contribution to the selected,
bounded START are checked. The interior arms accept either tagged value
for each instruction. The RSP's END readback, successor FULL, final
copied gate and tagged payload, guards, and SP acknowledgement are
checked independently.

| Machine | CPU queue observation | Raw DP observation | Raw SP observation |
| --- | ---: | ---: | ---: |
| N64 | 6,171–6,874 | 129,304–129,593 | 129,112–129,381 |
| Sealed ares v15 | 6,519–6,837 | 6,519–7,031 | 129,244–129,479 |
| Sealed Mupen v23 | Unobserved | 1,174–1,411 | 1,015–1,189 |

These Count brackets bound the CPU observations. Selected ares
reports MATCH and the raw timing and operand differences remain
in the trace. Selected Mupen reports DIFFERENT `0x92`.
It returns only the copied pair, reads the terminal incoming
source cursor on both sides of the call, and never observes FULL.

The earlier layout pilot showed a valid ID 393 CPU bracket from
row 5 offset `E88` to row 6 offset `000`, with the local cursor
at `1F88` and BUSY and FULL set on both reads. ID 393 now allows
a bracket to enter the adjacent row while the primary descriptor
remains active. It continues to compare the local cursor against
the normalized payload interval, excluding the source skip.
[ID 393 schedule](rsp.md#queued-write-during-a-maximal-imem-read)

Qualification USB wire SHA-256 `7c5a82c00af49a16467848bf108018228d40696e5d4cc1b22970905d8dbe7d7b`.
Holdout USB wire SHA-256 `4e218000a886e1bd9b65d525c369173894befd0f5f169f09244d02aa992c953d`.
Layout pilot ROM SHA-256 `9878885074fe26f487096b8e406ab97ac778a131c76856fc736473641d89cf04`.
Layout pilot wire SHA-256 `c54c96aed6c6414b59bedaf8c93e84ad9e1464ef5d414e1a408c1134fc030317`.
ares RAM packet SHA-256 `932e1c543e07134fbb006b63063d968a0e99350130572ce77dd11a54e9effd89`.
Mupen RAM packet SHA-256 `e3abce3cdd9db386439c7a3a64451dd790d7eab7de7148781f51f7c0bed5656d`.

## First queued DPC CURRENT and raw interrupt observations

Test 394's new observation was qualified at revision `feb549a`
with the pinned SDK. ROM SHA-256
`e1a8cc4b6fadb03831bd89f9c7b3f719f966c8624abea2d4442596c10e171c78`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 used four neutral
controllers and a cold volatile USB upload. The 595-row batch had 220
exact matches, 142 timings in range, 231 observations and one expected
breakpoint. The known EverDrive difference at 139 was the sole
exception. The targeted `RUN 394` also matched. All three corrected optical packets matched their USB generations.
[Standalone schedule](rsp.md#fetch-position-and-dpc-offer-before-a-queued-write)

| Machine | Batch result for 394 | First queued CURRENT minus START | Raw MI.DP / MI.SP | First queued Count bracket |
| --- | --- | ---: | --- | ---: |
| N64, three boots | MATCH | +0 bytes | 0 / 0 | 6,458–6,902 |
| Sealed ares v15 | MATCH | +16 bytes (END) | 1 / 0 | 6,512–6,752 |
| Sealed Mupen v23 | DIFFERENT 0x0E | Unobserved | Unobserved | Unobserved |

The physical span combines 12 samples on the qualified image
(6,458–6,902 Count) and 24 on two independently booted layout pilots.
The sampler and the new reporter were byte-identical in the two
images. Raw queued MI was either `00` or `10`; the new record
reports only DP and SP. All 36 physical samples retained the
selected START while DP and SP were clear. The accepted END
had already been read back by the RSP. The drained checkpoint
still observed END and DP before the separately requested BREAK.

The qualification-ROM ares capture reproduced END and raw DP in
all six repeats with the same aggregate result as the N64. Earlier
mapped-fetch trials on the original qualified 394 ROM restored
the physical queued ordering in all six ares repeats with the
same Count brackets and RSP offer/FULL observations. The composed
Mupen trial on that original ROM also restored the ordering and
matched the aggregate result. This check remains informational
while the physical distribution is characterized.

The layout-pilot ROM SHA-256 was
`fe8dbf3fc36733c56ee08bae34b132ea72554b6f3b6867ce94be243541150293`.
Moving the cached polling tables by 192 bytes in that build
shifted ID 396's measured Count-only-minus-polling progress from
+128 bytes on the preceding qualified ROM to +1,280 bytes on both
layout-pilot boots. The paired upper bound is now +1,536 bytes.
The absolute cursor bounds and the lower paired bound still apply.

Qualified USB wire SHA-256 `7ea57357a3e5c8a0b24577dfc392d0bcd1860b2fa183fab893156e95c9a3b49b`.
Qualified USB text SHA-256 `c64b48136cc2108e663ccdf78b0c76461b1314220f65ffb594e97e93087388da`.
First layout-pilot USB wire SHA-256 `4456da8edcc19af7215073fd30760061c33237c9eff7e5f09b7acc2392b77184`.
Second layout-pilot USB wire SHA-256 `96153fcddc869bf1b20274ffa0889aa409300f521a2d312595ac6fddeac56a98`.
ares RAM packet SHA-256 `41dacde8a7ab7616d9b5149822aaab195b8660a20a7c0b85e6d0a33ed1714491`.
Mupen RAM packet SHA-256 `356c01115041e51583148e65d05f426f79a71ecfc74bc5756314c137e1d4eab6`.

## RSP source cursor immediately before a queued write

Test 396 was built from revision `cbb8980` with the pinned SDK.
ROM SHA-256
`671a26ebb475e04fe4ada88023ec56e45089173e3c3f965e2f63160fb7f16de0`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 ran the ROM
from volatile USB with four neutral controllers. Both cold boots
produced 595-row batches with 220 exact matches, 142 timings in range,
231 observations, and one expected breakpoint. ID 139 retained the
known X7 boot difference. ID 393 and the new ID 396 passed in all four
USB generations of each boot, including the targeted ID 396 reruns.
All three corrected optical packets from the first boot matched their
USB generations.
[Standalone schedule](rsp.md#rsp-cursor-at-the-queued-write-offer)

The uninstrumented arm used the original ID 393 microcode, verified
word for word. Each companion arm adds an RSP source-cursor read
immediately before WR_LEN and a mailbox store after drain. All three
arms used blanked NTSC geometry, VI_CONTROL `13016`, width 320,
V_SYNC 525 and H_START 0. Every physical release sampled VI_CURRENT
192 and occurred 61–62 Count after reaching that phase. The shared
blanked geometry lets the companion align all arms to a live beam.
The standalone ID 393 test retains its separate VI-off schedule.

| Observation | N64 | Sealed ares v15 | Sealed Mupen v23 |
| --- | ---: | ---: | ---: |
| Pre-offer cursor, early SP polling (payload bytes) | 25,680–25,856 | 14,336 | 1,048,576 |
| Pre-offer cursor, Count-only wait (payload bytes) | 25,808–25,984 | 14,336 | 1,048,576 |
| Paired wait minus poll (payload bytes) | +128 | 0 | 0 |
| Original arm, first CPU FULL bracket (Count) | 9,082–9,404 | 8,286–8,885 | Unobserved |
| Instrumented polling arm, first CPU FULL bracket (Count) | 9,242–9,486 | 8,296–8,877 | Unobserved |
| Wait arm, Count before its first resumed status read | 12,124–12,131 | 12,088–12,089 | Unobserved |

Both N64 companion arms read row 6. Their offsets were 1,104–1,280
bytes with early polling and 1,232–1,408 after waiting. The first
status read after waiting saw BUSY and FULL together on hardware
and ares. N64 drain-bracket upper edges across the three arms were
130,331–130,451 Count. The CPU brackets track when the queued
descriptor was observed. The RSP operand independently tracks
source progress at the instruction just before the offer. The
physical offer itself has no Count timestamp. The +128-byte contrast
repeated in all 12 fresh pairs across the exact-ROM boots. A separate
calibration ROM recorded +272 to +512 bytes before preserving the
original CPU polling path for the standalone ID 393. The guest's
acceptance band includes margin for differences in observation schedule.

On the same ROM, ares read row 3 plus 2,048 bytes in both arms.
That is −11,520 to −11,344 bytes versus physical early polling and
−11,648 to −11,472 bytes versus the physical wait. Mupen read the
terminal primary cursor in both arms and never observed FULL.
Both selected builds differed at ID 396. The earlier passive ares
trace of the standalone ID 393 ROM used a distinct launch geometry
and observed the WR_LEN write directly. Its offer timing provides
a separate comparison.

USB wire SHA-256 `ee894f175bb87569b7ec4129a32ae9d04a9aca4a456283d57b1e60e3b06d5c0a`.
USB text SHA-256 `24f63c2d320499747da3475cafac95385d1286fee3130e07887e6c82ecc566b0`.
Holdout USB wire SHA-256 `d6f2021b0c07b242928dd4e561e9c137efedd200b1a2fac5f992b3b7b4259aa6`.
Holdout USB text SHA-256 `954597558f22a0252d5152f8c6aef8bcb0d39a494b0192014bd56c61fe05d518`.
ares RAM packet SHA-256 `5ad76ddec20e7c8cf63bcb0510cf313a8def4021b37cff2394d3f2ba8264dd2c`.
Mupen RAM packet SHA-256 `0f1e3bcc6ab625a57b04454cf6396050bfdce0a1a836260962b5b481ff833c21`.

## Autonomous second READ in the wrapping DMA pair

The exact on-demand ROM
`7c8ce0967420dc1603131198f47ab57c39caf0b424e580c7ed03764e73fa364a`
passed all six #1050 arms after each of two direct SummerCart64
NTSC cold boots with Expansion Pak and four neutral controllers.
Both descriptors move 1 MiB. The first ends at MEM/DRAM
`0000/5FE808` in the handshake control. The wrapping IMEM read
ends at `13F0/5FE810` with both LEN aliases `FF800FF8` in
both arms. The copied words, raw BREAK and ACK agree. The
original #390 and #395 RSP program bytes are unchanged.

Values are CPU Count. Launch brackets are relative to the
HALT clear. The service column subtracts the admission
bracket from the separate drain bracket. The last row
uses signed within-visit subtraction.

| Arm | First visible second-read BUSY | Second-read drain | Second-read service |
| --- | ---: | ---: | ---: |
| CPU handshake | +122,862…+123,176 | +245,680…+246,038 | +122,744…+122,985 |
| Autonomous | +122,770…+122,928 | +245,567…+245,640 | +122,666…+122,845 |
| Autonomous minus handshaked | −406…+66 | −471…−40 | −230…+99 |

On both boots, the independently sampled +250,000 Count
checkpoint already sees the entire second transfer drained in
this quiet synthetic fixture. The game Compare cut motivates
the checkpoint. Timing bands come from the two synthetic cold
runs.

The separately built startup selector
`b0200ef19efaeca9cd7c75f7629d3c2e1d59682b11d20ebb2bdbff86774342d5`
runs the same #1050 program after #1. Its direct SC64 control
also passes six of six. Against this exact selector ROM,
selected ares `b6d16d02…` puts autonomous admission
+57,323…+57,516 Count later and service +12…+256 Count
longer. Mupen core `9be5ccb4…` records SIG2, BREAK and the
terminal payload in all six arms but exposes no second-read
BUSY window. Its admission-to-drain interval stays unobserved.
The first prototype only patched the resident SIG2 instruction.
The qualified ROM also places it in the copied image, so
immediate replacement of that instruction retains the witness.

| On-demand ROM capture | Full transcript SHA-256 |
| --- | --- |
| Direct SC64 A | `124312bd39047c1839dcae5ba4ffce42f543b7982a1f0c7c3168b08c9ac099c8` |
| Direct SC64 B | `62d66fd40dfafd3f63b2f672c56a79b3c5a6e83ecde85cab0da88b6a6e09243b` |

The validation archive indexed by the on-demand ROM SHA-256
retains the exact ROM and ELF, raw USB transcripts, signed
differences, native trace exports and component lock
`39496a0d96acc64473407334c99065e76b8053873d5698ee1b6a355e6ae433d9`.
Candidate `b8f092a` and the exact cold repeat of main
`531a5a7` matched all 872 prior default outcomes. The added
default entry is the expected on-demand skip. Main also
recorded the known #1144 mixed-aperture result in two other
cold batches. Candidate cold boot B hit one #1137 first-pair
miss, with CURRENT/STATUS `270030/1E8` then `270118/1E8`
on its retry. The #1137 object and linked sampling and
scoring instructions are identical. Another exact cold boot
and six targeted reruns on each ROM all passed #1137. The
archive retains the miss, both matched default batches and
the repeated #1137 controls.

[Fixture and decoder](rdp.md#autonomous-second-read-timing)


## Signed START-to-NOP timing for sequential wrapping DMA

Test 395 was built from revision `81f80ee` with the pinned SDK.
ROM SHA-256
`54b5e1682351c8429ad61479a103f2934c34643f6ee34c1df592374c2bae9bb7`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 ran the ROM
from volatile USB with four neutral controllers. Both cold boots
completed 594 rows with 219 exact matches, 142 timings in range,
231 observations and one expected breakpoint. The known X7 boot
difference at 139 was the sole exception. Both `RUN 390` and
`RUN 395` passed. The second boot provided all three refreshed optical packets, which matched USB generations 1, 1 and 2.
[Standalone schedule](rdp.md#sequential-wrapping-dmem-and-imem-reads-before-dpc-admission)

The ID 395 batch result is the median of the three signed midpoints
from ID 390's immediate, zero-spacing START and NOP brackets. The
raw USB trace reproduced that value on each boot. `RUN 395`
measured a new cohort and preserved the preceding ID 390 trace.
The two batches and two standalone timing reruns returned
123,696, 122,924, 123,798, 128,066 Count, all inside the
120,000–132,000 Count window. The spaced N64 brackets were
122,558–128,520 Count.

| Machine | ID 395 batch result | Immediate START to NOP | Drained START to NOP | First DMEM drain from launch |
| --- | ---: | ---: | ---: | ---: |
| N64 | 123,696 | 122,588–128,444 | 146–396 | 122,764–128,604 |
| Sealed ares v15 | 306 | 146–630 | 149–281 | 180,257–180,356 |
| Opt-in ares first-fetch hold | 122,780 | 122,606–123,008 | 149–281 | 180,257–180,356 |
| Sealed Mupen v23 | 998 | 949–1,031 | 941–1,033 | 0–248 |

All entries use CP0 Count. The N64 bracket ranges cover both cold
USB batches and their targeted ID 390 reruns. The selected ares build
and the opt-in first-fetch hold both pass ID 390. ID 395 now shows
the selected build outside its lower limit by 119,694 Count and
the opt-in inside the window. The drained bracket and the separate
first-DMEM bracket coincide in the two ares captures. The opt-in
comparison uses the same ROM, the existing experiment with a
separately linked RDP object, and the extended host packet reader.
The selected Mupen capture retains its ID 390 structural difference
and supplies an independently observed START-to-NOP interval.

Initial USB wire SHA-256 `fe444a11b0dbe629c71ec3a8b097119d4147f02f1c4173e7fb3c3e7d9a0889ef`.
Initial USB text SHA-256 `4e65e2662d3d271e9f43c05a401fb25984cf64b86d978e2fc75458688c1e17fa`.
Second USB wire SHA-256 `bb09f52f2ef104864e04440810f95adf65ee8ae6a33d3da9c04182ff820cf43a`.
Second USB text SHA-256 `6bba06a5ec8546dc0fd09d5604e4cf2487268d4aa7cf6ef8974df7573570ab91`.
ares RAM packet SHA-256 `2984b26fde2202e082e16d2291a379bef51f58b0916f40e0e712385053d9725b`.
Opt-in ares RAM packet SHA-256 `167eec60b2ac8ad6682d8d4896f4f383997264b012f50551bfec1900c277dd9b`.
Mupen RAM packet SHA-256 `0f8d05ad1f0d3c2efca0510042c2983251c9ac4a25afe2bbfe2b655f74e1a9b3`.

## Active IMEM fetch and the DPC offer before successor admission

Test 394 was built from revision `0ff19f9` with the pinned SDK.
ROM SHA-256
`00f79b68666c2cdd54591227ea92c249206de3ed6cf9658aa14cf73cdf0d2cd5`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 ran two cold
volatile USB boots with four neutral controllers. Both 593-row
batches and the targeted `RUN 394` passed. Each batch had 219 exact
matches, 141 timings in range, 231 observations and one expected
breakpoint. ID 139 retained the known X7 boot difference.
Both exact-ROM boots returned blank optical frames. The previously
qualified ID 393 ROM also produced blank frames in a capture control
while its full USB batch passed. The earlier verified screenshots
continue to document that ROM.
[Standalone schedule](rsp.md#fetch-position-and-dpc-offer-before-a-queued-write)

The RSP sampled BUSY on both sides of the call in row 0. Slot
`080` executed the copied load and picked list A. Slot `F00`
executed the resident load and picked list B. The selected END
was readable before the successor request with FULL clear.
The RSP observed FULL set after the request. At the CPU queued
checkpoint, DPC CURRENT was the selected START and both raw
MI.DP and MI.SP were clear. By the drained checkpoint, CURRENT
had reached the selected END and MI.DP was pending. Raw MI.SP
first appeared after the later requested BREAK. SP ACK left
MI.DP pending. Both arms copied the exact final-row write payload.

| IMEM slot | Source offset across call (bytes) | START → END relative to RDRAM base | Queued sample (Count) | Drain sample (Count) | Raw MI.SP (Count) |
| --- | ---: | --- | ---: | ---: | ---: |
| `080` copied | 1,632–2,432 | `+0x1A00` → `+0x1A10` | 6,489–6,847 | 129,264–129,554 | 129,727–130,161 |
| `F00` resident | 1,536–2,432 | `+0x1A10` → `+0x1A20` | 6,551–6,863 | 129,279–129,540 | 129,768–129,974 |

These are enclosing observation brackets across the two exact-ROM
boots and their targeted reruns. The first calibration ROM
`cb321a0f7d0116e95c87f16a2a4b5748597d94f399b447b258240b7e92c0a09f` reproduced the choices and ordering.
Its changed RDRAM layout moved the paced-RDP buffers and affected
ID 378. The qualified build reuses queue helpers and renders
the same summary rows from a table to retain the paced-RDP
placement. The existing ID 393 RSP instruction words are unchanged.

On the same qualified ROM, ares v15 passed and selected both
offers. At its queued checkpoint, DPC CURRENT had already reached
the selected END and raw MI.DP was pending. The test retains
this difference in the raw trace. Mupen v23 selected list A in
both arms after the incoming cursor was terminal and returned
no active queue sample. It reported `0x0E` and kept the final
payload and independently requested BREAK/ACK checks. The ares
comparison used sealed machine objects and an extended packet
reader. This fixture uses its own row, input pointers and lists.

First boot USB wire SHA-256 `c900b7c1ca0c457a35963599392b07597aa3b187add370a6f69b5b3fc72dcac0`.
First boot USB text SHA-256 `920a2ad4294ff68c8c5800802b303229d7acb76ced3764eeb8cd1f14a13cb605`.
Second boot USB wire SHA-256 `d1cf3036be8e7277a77f2a8af37004127cdafe78d2c90e95857ab07f1bbdf083`.
Second boot USB text SHA-256 `e26f4bd7fae2d03fb6c16304e7294d5d877b3cfb8dbb42dd9a78496d354f5cd8`.
ares packet SHA-256 `355a5bad3891b46a0b5e6ebf3f73855155e027246aa8ec164a8d71cf8a35352f`.
Mupen packet SHA-256 `677877e3225bff4c40e8e045b49f42c1f3e28c0245dfb55ea09286a0ff75aef6`.

## Queued write during a maximal IMEM read

Test 393 was built from revision `b112b0b` with the pinned SDK.
ROM SHA-256
`3d6e9017416316981308e3fa0033eb72a8a2449957f38ea2e86138c723cd1f51`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
volatile USB upload after 5.030 seconds powered off
with four neutral controllers. The 592-row batch and targeted
`RUN 393` passed. There were 218 exact matches, 141 timings in range,
231 observations and one expected breakpoint. The known X7 boot
difference at 139 was the sole exception. The three refreshed
optical packets matched USB generations 1, 1 and 2.
[Standalone schedule](rsp.md#queued-write-during-a-maximal-imem-read)

The RSP reported FULL after offering the 2,048-byte write.
The CPU saw BUSY+FULL at all three primary row checkpoints and
read the original destination sentinel during the active transfer.
The write consumed the final IMEM row data, and DPC CURRENT stayed
constant. MI.SP was clear through both DMAs and the drained hold.
BREAK halted in both arms and asserted raw MI.SP only with
INTR_BREAK enabled. CPU ACK cleared it.

The promotion bounds use the last sampled BUSY+FULL and the first
BUSY successor bracket. The drain bounds use the last sampled BUSY
and first terminal sample. An IRQ-disabled BREAK is timed by BROKE.

| N64 arm | Promotion (Count) | Drain (Count) | Request to BREAK witness (Count) |
| --- | ---: | ---: | ---: |
| INTR_BREAK clear | 129,054–129,505 | 129,346–129,778 | 0–223 |
| INTR_BREAK enabled | 129,036–129,408 | 129,348–129,682 | 15–163 |

The active payload progressed at 8.47–8.58 bytes/Count between
the first two queued-row samples. The earlier calibration ROM
`9987bede23caaf6a4b00893decc3ef12b3eeadd9e0dae7d2da4886dbd152b367` also passed the batch and
targeted rerun. A CPU SP-DMEM read in the pre-drain polling path
had obscured active samples in earlier pilots. The qualified CPU
poller samples registers and reads DMEM after the terminal witness.

On the same ROM, sealed ares v15 reported FULL and copied and
acknowledged correctly. Its early BUSY+FULL bracket was at row 8 in
all six trials. The exact-ROM console captures saw row 6 within the
qualified rows 4–6. Ares promotion
at 129,031–129,285 Count overlapped the physical bounds and its
active rate was 8.49–8.57 bytes/Count. Sealed Mupen v23 never exposed
a queued or active successor bracket. Both cursors were terminal by
10,257 Count, the upper bound of the first recorded sample in its
slowest repeat. The guest's fallback observation after that point
supplied no drain timing. Mupen still matched the final data and
the separate BREAK/ACK control. Ares used sealed machine objects
with the extended host packet reader.

USB wire SHA-256 `bc6ba521ee07da51932172600d445b4c9227f5da5999a4eb5de2051a3da3514d`.
USB text SHA-256 `1055c4a33a9075848222bd1709357cd5b8741496134c336fcd143eafdd68fb36`.
ares RAM packet SHA-256 `da8be4dd21ca8170ab43e4143a70b3a53c9c349424e38d4491bed3e0de7814ce`.
Mupen RAM packet SHA-256 `9b974226edafe84f2166c5516773f43e2b80d0e641dd78d13e0e1f0eece70d5b`.

## RSP completion timing with DMEM FC0 scratch data

Test 392 was built from revision `a2a8721` with the pinned SDK.
ROM SHA-256
`155374b80123861e7e0a8feb79b3502ef7dde80afe975126dc3d13c37a4800c9`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
volatile USB upload after 5.025 seconds powered off
with four neutral controllers. The 591-row batch and targeted
`RUN 392` passed. The batch recorded 217 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. ID 139 retained the
known X7 boot difference. Both exact-ROM runs returned blank optical
frames. The previous ROM, which produced the current README screenshots,
also returned blank optical frames when replayed as a capture control.
The README screenshots retain their earlier qualification.
[Standalone schedule](rsp.md#scheduler-timing-with-scratch-data-at-dmem-fc0)

Both arms started with FC0 set to 2 and rewrote it from a private input
after release. The RSP ran the same program and verified checksum,
DMA data, both terminal cursors and BREAK state for every sample. Each CPU
Count bracket spans the last clear and first set raw MI.SP reads. All
measurements use the timestamp before the SP release write. The emulator
packets come from the cold batch. The N64 range covers two cold boots
and the targeted USB rerun from each boot.

| Machine | Retain 2 (Count) | Store `01600160` (Count) | Changed minus retained (Count) |
| --- | ---: | ---: | ---: |
| N64 | 30,729–30,776 | 30,729–30,749 | −47 to +20 |
| ares v15 | 30,726–30,784 | 30,741–30,769 | −43 to +43 |
| Mupen v23 | 36,000–36,028 | 11,001–11,008 | −25,027 to −24,992 |

Ares differed from the N64 brackets by −50 to +55 Count in
the retained arm and −8 to +40 Count in the changed arm.
Sealed Mupen differed by +5,224 to +5,299 and −19,748 to −19,721
Count respectively, with a timing failure bitmap of `0x18`.
Both emulators completed the same work and passed the DMA, BREAK and
ACK checks. The selected Mupen core rereads FC0 at each cooperative
RSP slice and uses the data to choose the resume delay. The ares run
used sealed machine objects with an extended host packet reader.

Two earlier cold boots bracketed the signed contrast at −30 to +34
and −29 to +32 Count. Those runs calibrated test 392. Their changed
BSS layout moved the paced RDP buffers for ID 378. The qualified build
places selected RSP trace and backup buffers after the timed buffers,
restoring the original paced RDP addresses. It also programs the VI
mode so the launch phase is available during an emulator's cold batch.

USB wire SHA-256 `31902f9bf2e30ad1be75d5f55734107decfa253d57fc829be856cb20c9c10d4d`.
USB text SHA-256 `659b0c0f78187d0d477e817b3794b44a918eb5ffa4f163d568d1486760e234fa`.
Second boot USB wire SHA-256 `f6c983d95db9be31097d74fcc7ad8abab854bd982e46fa41e61b396cf05669dd`.
Second boot USB text SHA-256 `c8a895bd6e956238e6bd5d5aaa23f626ec380c36b78910e7cd0708d62b40e51f`.
ares RAM packet SHA-256 `9d0ce8e7db247fe1deae8c1bb00792a20abc44a8f1a3ffb98558417873cbffe3`.
Mupen RAM packet SHA-256 `b4dad324a34f4b7d942eaec226a3eadea05abc625966d149e52a30dba85e47fc`.

## Serial DMA before the first wrapping DMEM descriptor

Test 391 was built from revision `095fb8a` with the pinned SDK.
ROM SHA-256
`ca195aa85dcca5954e54225815e11b99dd1fe6eb9fc2ad0da34538eaf89be48c`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
volatile USB upload after 5.025 seconds powered off,
with four neutral controllers. The 590-row batch and targeted
`RUN 391` passed. The batch had 216 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. The known
X7 format difference at 139 was the sole exception.
All three optical packets matched USB generations 1, 1 and 2.
[Standalone schedule](rsp.md#serial-dma-before-a-wrapping-dmem-read)

The serial arm executed 256 128-byte reads before the giant DMEM
descriptor. The control changed the RD_LEN write to NOP. Both
completed the giant payload and verified the final cursor and
prelude witness. Each quiet sample came from a separate launch
at the same VI line, with scanout blanked and the CPU reading
Count until the target. The timing brackets encompass the
ordered MMIO reads at each checkpoint.

| Arm | Giant BUSY onset (Count) | Giant BUSY clear (Count) | Active duration (Count) | Payload at +40k | Payload at +84k |
| --- | ---: | ---: | ---: | ---: | ---: |
| NOP control | 2,700–2,799 | 126,379–126,504 | 123,586–123,786 | 316,160–316,424 | 689,536–690,016 |
| Serial read prelude | 9,325–9,410 | 132,964–133,040 | 123,554–123,703 | 261,816–262,272 | 635,008–635,776 |

The serial arm added +6,529 to +6,692 Count to the
paired onset brackets. At +6,000 Count the NOP arm was in the
giant DMA, and the serial arm still had the short-read geometry.
Both were drained at +180,000. The two quiet interior brackets
gave 8.37–8.60 bytes/Count for the NOP arm
and 8.37–8.58 for the serial arm. These
sample-interval rates use the full Count and cursor brackets.

On the exact ROM, ares v15 observed serial-arm giant BUSY at
6,359–6,413 Count (-3,051 to -2,912
relative to N64). Its giant active duration was 180,171–180,271 Count.
Its two quiet serial-arm samples gave 5.77–5.87
bytes/Count. Both arms were still busy at +180,000. Sealed Mupen
v23 exposed no giant BUSY transition. Both emulators completed
the payload and terminal state. Ares used its sealed machine
objects and the extended host packet reader.

The calibration ROM ended each trial with BREAK and passed
before the timing bounds were assigned. Its SHA-256 was
`9903d8cd7f7103ed03db2e89c4ac37f9fac631a44f0e10169fd83ea7eac33bca`.
The parked Y79 measurements motivated separate onset and active
duration checks. The numeric bounds use this standalone schedule.
The first build with those bounds passed 390 and 391, and the
full batch exposed changed #1024 polling cadence. That build
moved the boot TV word used in its loop. The qualified build
resolves the TV deadline before polling. The existing #1024
acceptance bands passed on the qualified ROM.

USB wire SHA-256 `24f8a4acd678a1cb36b239656289ac3c1167e242d23f30784fe8211e99b97b4e`.
USB text SHA-256 `69d6fc1a591a60bd6241930f4c4ab8a70f0127d1d79a33fed90a4585c1ebb4db`.
ares RAM packet SHA-256 `a5cf8f39b09bbe8ddb2996556e4aff4cfd1305fbef2da9f45f50f98efaca8f01`.
Mupen RAM packet SHA-256 `aa11378093c1871f383a74dbdaeb48beae945876612a8a45436ac628f943595a`.

## Sequential wrapping DMA and DPC admission

Test 390 was built from revision `ed5cc0f` with the pinned SDK.
ROM SHA-256
`678960d86f5a88b99f899e9be57a65fc56e721b6763c6a1fa287bfedaba4e717`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
volatile USB upload after 5.025 seconds powered off,
with four neutral controllers. The 589-row batch and targeted
`RUN 390` passed. The batch had 215 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. The known
X7 display format difference at 139 was the sole exception.
All three optical packets matched USB generations 1, 1 and 2.
[Standalone schedule](rdp.md#sequential-wrapping-dmem-and-imem-reads-before-dpc-admission)

The RSP latched DMEM words `3460fc00` and `3460ffff` after the
first read. The immediate arms executed the resident gate with
operand `08` at both spacings. The drained control executed the
replacement with operand `18`. All final IMEM images contained
the replacement instruction `34060018` at the gate. Both final
banks matched their source views, including the shifted IMEM
source. The START-only state left CURRENT and END at the prior
range. The NOP prefix reached its own END before the FullSync
extension. MI.SP and MI.DP were observed and acknowledged separately.

The ranges below combine three repeats per arm in the batch and three
in the targeted run. All values are CP0 Count. BUSY is relative to the
CPU's release following the first drain. The other columns are relative
to the original RSP launch. The ranges include guest polling overhead.

| Gate schedule | Release to second BUSY sample | START offer | NOP prefix accepted | Raw MI.SP | Raw MI.DP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Immediate, zero iterations | 82–278 | 124,063–129,187 | 247,899–257,181 | 248,084–257,402 | 248,120–257,644 |
| Immediate, 2,048 iterations | 6,185–6,312 | 130,114–134,848 | 253,386–261,998 | 253,571–262,240 | 253,607–262,240 |
| Drained, 2,048 iterations | 6,187–6,335 | 253,327–263,177 | 253,464–263,524 | 253,644–263,754 | 253,680–263,945 |

On the same ROM, sealed ares v15 matched the three gate choices,
the bounded DPC ranges and the final data. It still had DMA BUSY
set at raw MI.SP in both immediate arms. The N64 had drained by
that snapshot. In the zero-iteration arm, the ares START-to-prefix
bracket was 103–723 Count, compared with 123,583–128,484 on N64
(-128,381 to -122,860). The guest retains that timing
difference in the trace. Ares used sealed machine objects and the
extended host packet reader.

Sealed Mupen v23 gave the replacement operand in all three arms
and exposed no second BUSY sample. It completed both banks and
the DPC sequence through the replacement range. The raw event
brackets and gate outcomes come from this authored program. The
parked Y79 trap and continue receipts use their own helper schedule.

The independent N64 pilot used ROM SHA-256
`203e4053038d451e0d6d84254271bd142e1e710c8cadd0bca5d1d94d07099530`.
It reproduced the gate choices in the batch and targeted rerun.

USB wire SHA-256 `5cdf28f01d9166394eebe4ad40b76b615510ffb6f9ff45b4994d777acf828101`.
USB text SHA-256 `6e72fc21e552f8550afd4c48f7c81fbc7c21c7ec864679fc6bf5be63d798e3a5`.
ares RAM packet SHA-256 `f7358e5bb221f46c504b628022697af85ce30c4845b3b3dae9eb454d9015c57f`.
Mupen RAM packet SHA-256 `ce1f77f47e0e27e034674d44c4feaf356e47f57e25272fe159bbc52a741a79d5`.

## Successive RSP BREAKs and late DP during an IMEM DMA schedule

Test 389 was built from revision `f83e5c6` with the pinned SDK.
ROM SHA-256
`2a1d67c04d31ad167b8f0fc155ef10ac23739f6aebb8167e03474016d61fb682`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
volatile USB upload after 5.022 seconds powered off.
Four neutral controllers were present. The 588-row cold batch and
targeted `RUN 389` passed. The batch had 214 exact matches, 141
timings in range, 231 observations and one expected breakpoint.
The known X7 display format difference at 139 was the sole exception.
All three optical packets matched USB generations 1, 1 and 2.
[Standalone schedule](rsp.md#successive-break-notifications-during-imem-dma-with-prior-and-later-dp)

Both active arms latched two distinct MI.SP assertions with SIG1/SIG2
clear and INTR_BREAK set. The CPU acknowledged each and observed that
HALT and BROKE stayed set. The RSP witnessed BUSY and matching source
and local cursor progress before each BREAK. The later END was offered
before the second BREAK, and the later raw MI.DP came with DMA drained.
The idle control set SIG2, then produced a second HALT/BROKE observation
with INTR_BREAK clear and MI.SP quiet. Both DP and terminal DMA controls
passed. The first launch pilot showed that an immediate maximal DMA
could defer even the prior list until drain. The qualified schedule
gives that prior list a short pre-DMA overlap with the running RSP.

The following CP0 Count ranges combine three trials per arm from
each of the cold batch and targeted run. Time zero is RSP launch.
The second BREAK in the idle control uses a HALT/BROKE bracket.

| Arm | Prior MI.DP | MI.SI | BREAK 1 | BREAK 2 | Later MI.DP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Idle DMA | — | 60,101–60,170 | 62,661–63,544 | 62,988–63,968 | 65,753–66,700 |
| Drain prior graphics | — | 60,111–60,167 | 63,671–63,760 | 64,164–64,252 | 139,407–139,485 |
| Prior graphics outstanding | 2,679–2,732 | 60,102–60,154 | 63,556–63,664 | 64,061–64,160 | 139,369–139,484 |

In the outstanding arm, the source brackets at MI.SI covered
405,440–406,144 delivered payload bytes of 1,048,576.
The guest scores the event and cursor relations and retains the Count
ranges as observations.

On the exact ROM, sealed ares v15 matched the prior-DP, SI and
two BREAK witnesses. The outstanding arm gave later MI.DP at
66,351–66,389 Count (-73,133 to -72,980 against
the N64 envelope). It raised that later DP while IMEM DMA was busy in
both active arms. Sealed Mupen v23 reached SI with the DMA drained
and exposed the later DP pending at the second BREAK. Both references
used the same original microcode and private payload as the console.
The ares run used sealed machine objects with the extended packet
reader.

The r29 six-VI game receipt is context for the fixture. It records
different initial graphics and SP task states in the reference arms.
The device schedule and Count ranges above come from the original
Accu64 workload.

USB wire SHA-256 `a6af5be02ba24ea00ad7745555f9f9f729522a4c3e361d2193b1040929888769`.
USB text SHA-256 `913a45a41a3e03438dbf16f66efeae08fd024033f14e5b7ef2116146c67412be`.
ares RAM packet SHA-256 `bd3d00a1cbeddd09c7fe0861a54d1f0c8803be8844438c7585e4ec34ba27a810`.
Mupen RAM packet SHA-256 `795a013eaa6f1f77d2898e9519230007aa8952552866418fb1b73c26c9db0e9a`.

## Canonical RSP DRAM cursor during active IMEM DMA

Tests 282–284 were built from revision `b61985b` with the pinned SDK.
ROM SHA-256
`ffc9031410f4c7d9be1e15fde05f6c70ff17a089e707cbc301489430abd22112`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold booted the
volatile USB upload after 5.023 seconds powered off,
with four neutral controllers. The 587-row batch and targeted reruns
of all three arms passed. The batch had 213 exact matches, 141 timings
in range, 231 observations and one expected breakpoint. The known
X7 display format difference at 139 was the sole exception.
[Fixture and qualification rules](rsp.md#rsp-side-mem_addr-during-imem-dma)

The canonical RSP read after staging the new DRAM address returned
the primed cursor `245808`. The first BUSY bracket then read the
submitted base in each arm. The boundary arm advanced from
`245ff8` to the page boundary `246000` in that first bracket
and went on to the 128-byte parcel endpoints. The unaligned long
arm began at `245d88` and reached `246b80` and `246c00` in the
last BUSY bracket. The payload, guards and final CPU and RSP
cursors passed independently.

The elapsed Count includes the fixed 16,000-Count CPU quiet period.
The bracket indices come from the fixed 13-instruction RSP sampling
loop. The readback band describes the measurement schedule.

| Arm | BUSY bracket indices | Submitted-base / interior / first-page reads | CPU readback Count |
| --- | --- | --- | ---: |
| 282 | 0 | 1 / 0 / 0 | 16,112 |
| 283 | 0–6 | 1 / 13 / 0 | 16,092–16,112 |
| 284 | 0–6 | 1 / 13 / 2 | 16,092–16,112 |

The standalone N64 packet recorded the boundary stop at `33b000`
after `33aff8`, then equal DRAM reads at `33b900` in samples 5
and 6. The long arm read `33bb80` then `33bc00` in sample 6
after submission at `33ad88`. Its delayed readback ranged from
16,036 to 16,058 Count across the three arms. The standalone
raw packet SHA-256 was
`d791cbd704ec09b142d4017036ae54fbb77db858e25f4402883874fd4df75bbd`.

On the exact Accu64 ROM, ares v15 exposed 23 BUSY brackets in each
long arm, with both operands equal to the submitted base every
time. The short arm exposed zero. Sealed Mupen v23 exposed zero
BUSY brackets in all three arms. Both passed the final cursor
and payload checks. The ares replay used sealed machine objects
and the extended host packet reader.

The first boot had a complete USB record and blank OBS captures.
The second cold boot on the same ROM supplied the checked-in
screenshots. All three optical packets matched USB generations
1, 1 and 2 from that second boot.

USB wire SHA-256 `9d5985724c58db238d47d26362dc2b23a71fe8bdad7aae53e10b1fd5094426c0`.
USB text SHA-256 `3cef12920040d764b4019dc76b04fd7fb50556b17b9043ea7c6fc9c2db576d86`.
ares RAM packet SHA-256 `696da63b385e4ee59b9801d54ee42ecd6c757bc959afa798736d36e05f3527d1`.
Mupen RAM packet SHA-256 `1d36424acb7cec29bd3b3cf801e030d7c68971057fc8c8cb01693f5c47c19408`.

## RSP operand visibility within wrapping IMEM rows

Test 388 was built from revision `21e3085` with the pinned SDK.
ROM SHA-256
`0c603a8d53dca8790c8503fe5f7d13fc95913292f15409962107502ad7b43069`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold booted the
volatile USB upload after 5.030 seconds powered off,
with four neutral controllers. The full batch and targeted `RUN 388`
passed. The 587-row batch had 213 exact matches, 141 timings in range,
231 observations and one expected breakpoint. The known X7 display
format difference at 139 was the sole exception. The three optical
packets matched USB generations 1, 1 and 2.
[Fixture and geometry](rsp.md#rsp-operand-visibility-within-a-wrapping-imem-row)

All eight active brackets across the batch and targeted rerun observed
BUSY before and after the calls. The JAL target executed the current
row's tag. The JR delay slot executed the preceding row's tag. The
RSP stored both full operands while the descriptor continued, and
the CPU read the saved values after drain. The idle controls returned
both resident tags and both final-row tags. Terminal cursors, residual
length and the last IMEM bank passed.

| Active row | JAL target operand | JR delay-slot operand | N64 source-cursor offsets in the row | ares v15 offsets |
| --- | ---: | ---: | ---: | ---: |
| 1 | `53010000` | `6e000000` | 2,184–2,952 | 2,560–3,072 |
| 5 | `53050000` | `6e040000` | 2,216–3,112 | 2,304–2,944 |
| 9 | `53090000` | `6e080000` | 2,248–3,016 | 2,432–2,944 |
| 13 | `530d0000` | `6e0c0000` | 2,280–3,176 | 2,432–3,072 |

Ares v15 passed all three arms on the exact ROM using sealed machine
objects and the extended host packet reader. The offset differences
remain in the raw traces. The guest checks DMA parcel order and
retains the measured offsets as observations. The Y79 operand
divergence remains open. The game observers reached the same P3
trap PC with different operands and already differed at earlier
SP and DPC stages.

On the same ROM, sealed Mupen v23 returned `530f0000` and
`6e0f0000` in every active sample with BUSY clear and the source
cursor already terminal. It passed both idle controls and the final
bank check. The active cursor and operand bits gave `DIFFERENT 12`.

The first pilot used short rows and exposed that successive local
rows advance through the IMEM bank. The fixture uses full-bank
rows with identical driver instructions so each row can revisit
the same two slots. The full-bank pilot and the exact release both
passed. The release builds the AI module for size to preserve the
earlier LW refill probe and scratch placement.

USB wire SHA-256 `3b4ad52e92f24fa99bad246f83449c5c2573671bcf782fac601e6de9da16a309`.
USB text SHA-256 `177b732d0d279d1529bdb7a74170d0615311b049343ef4eb8385b4bafb11e5af`.
ares RAM packet SHA-256 `d525617087823eaf80ce439815afa03351bb7aa15b399619041cb35e863e9abe`.
Mupen RAM packet SHA-256 `cea28254d454935ac4e713b28f99fad5f0fc5abf67ffa5248cc3d31fc53b52ba`.

## Maximal wrapping IMEM DMA and the next fetch

Test 387 was built from revision `80d15d2` with the pinned SDK.
ROM SHA-256
`26cbba790d70197edce5ffec5ec97d5307bac78fe5607d541c0da4d6f1f74638`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold booted the
volatile USB upload after 5.030 seconds powered off,
with four neutral controllers. The 586-row batch and targeted
`RUN 387` passed. The batch had 212 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. The known
X7 display format difference at 139 was the sole exception.
All three optical packets matched USB generations 1, 1 and 2.
[Fixture and geometry](rsp.md#the-next-fetch-during-a-maximal-wrapping-imem-read)

All six trials executed resident marker `4d31` immediately after
`MTC0 SP_RD_LEN`. MI.SP was followed by a HALT/BROKE/BUSY status
read at PC `548`. After drain the replacement executed marker
`4d32`. The final SP_MEM_ADDR was `13f0`, SP_DRAM_ADDR was exactly
2,091,016 bytes beyond the aligned source, and RD_LEN was
`ff800ff8`. Every last-row word and the DMEM guard passed.

The envelope below includes the cold batch and the targeted rerun.
Brackets are CP0 Count relative to SP release. Each row checkpoint
showed BUSY and a local cursor that fit between the two source
cursor reads in that row. The guest scores progression and order
and retains absolute timing as an observation.

| Observation | N64 Count bracket |
| --- | ---: |
| Raw MI.SP after resident instruction | 0–197 |
| Cursor target row 0 | 197–610 |
| Cursor target row 4 | 2,085–2,442 |
| Cursor target row 64 | 31,092–32,980 |
| Cursor target row 192 | 92,669–96,713 |
| Cursor target row 255 | 122,875–128,075 |
| DMA drain | 123,195–128,404 |

Earlier console pilots executed both markers correctly and showed
that a status read before MI.SP could miss BREAK. A cursor bracket
could also span a skipped gap. The qualified guest samples status
after MI.SP, holds off CPU interrupt dispatch and retries samples
that cross a row boundary. Initial pilot ROM SHA-256 `26ef7d28b08672aadd9a86f09869bb8874ad2873f523e42a5a41f8ec91f55f9e`.
The subsequent pilot ROM SHA-256 was
`486c35216c1eba03fff824bf68b8b46692fc31de0b918ae7663799655d0c9924`.
Test 387 passed its cold and targeted trials on ROM
`7ad300e82730df0f16b7b844ebe53bec324441882bcd5c58f0602ec61c11b175`.
That link moved the existing LW refill timing buffers. The clean
qualification build compiles the SI module for size to restore
both buffers to their previously qualified addresses.

Sealed Mupen v23 on the same ROM executed replacement marker
`4d32` on the first pass in all three trials. It exposed no in-flight
row checkpoints. DMA drain was observed at 0–171 Count
(-128,404 to -123,024 relative to the N64 envelope).
The full payload, terminal addresses and after-drain execution passed.
The result was `DIFFERENT 86`. The pinned build
manifest SHA-256 is `a92e1843a9af1ded5c3de3e2a88e9b77343243e8000b2d2f361a9c8559400881`.

USB wire SHA-256 `a46eed4353517fecccf7376b7c6a134ccb088940297c835b7dbbf4435c9b32fd`.
USB text SHA-256 `102a44d603e8566fe9966fe668643f3791593b623aa4d43000a8480805cda1e8`.
Native RAM packet SHA-256 `6f18ed1a3bb4315896f37e87b47dd01e4a4b2a8b792a314ac831e8f4089c3410`.

## RDP rectangle fill completion cost

Test 386 was built from source revision `cc494a6` with the pinned SDK.
ROM SHA-256
`4ab9e6e843375182b15ca46b9d038dad86764a104fee511e8679b300e021b6bc`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the
ROM over volatile USB with four neutral controllers after
5.027 seconds powered off. The cold batch and
targeted `RUN 386` passed. The 585-row batch had
211 exact matches, 141 timings in range,
231 observations and one expected breakpoint.
The known X7 format difference at 139 was the only exception.
The checked-in optical packets matched USB generations 1, 1 and 2.
[Standalone schedule](rdp.md#rdp-rectangle-fill-completion-cost)

Three repeats per arm from each of the cold batch and the targeted
rerun give the following CP0 Count envelopes. Timing brackets are
relative to the CPU's final END write. A slightly negative lower
CURRENT bound reflects overlap with the write bracket.

| Geometry | Pixel visits | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: |
| Two 320×60 repeated | 38,400 | 8–51 | 16,721–16,875 |
| Eight 320×60 repeated | 153,600 | 34–77 | 66,654–67,324 |
| Two 320×240 repeated | 153,600 | -2–67 | 66,449–67,010 |
| Eight 320×240 repeated | 614,400 | 34–77 | 265,530–267,796 |
| Eight 320×60 strips | 153,600 | 34–117 | 66,618–67,228 |

With rectangle count fixed, the extra 180 lines added
+49,706 to +50,157 Count for two draws and
+198,854 to +200,494 Count for eight draws. That is
about 0.43 Count per extra pixel visit at these sizes. With the pixel
visits held fixed, splitting the two full rectangles into eight
strips added +148 to +239 Count.
The extra packet groups also introduce strip boundaries. Terminal
CURRENT preceded raw MI.DP in every physical arm, and the final
cursor and framebuffer checks passed.

Pinned Mupen v23 on the exact ROM reached terminal CURRENT and passed
the framebuffer checks. It reported 11–25 Count to raw MI.DP across
all five arms and failed their timing assertions.

The sealed ares v15 machine objects ran the same ROM through the
ordinary results menu. The host reader supplied controller input
and captured generation 2. Its raw END-to-DP intervals were:

| Geometry | ares v15 raw MI.DP | ares minus N64 |
| --- | ---: | ---: |
| Two 320×60 repeated | 20,057–20,087 | +3,182 to +3,366 |
| Eight 320×60 repeated | 80,183–80,213 | +12,859 to +13,559 |
| Two 320×240 repeated | 79,721–79,751 | +12,711 to +13,302 |
| Eight 320×240 repeated | 318,823–318,852 | +51,027 to +53,322 |
| Eight 320×60 strips | 80,183–80,213 | +12,955 to +13,595 |

The ares matched-coverage strip contrast was
+432 to +492 Count.

The independent hardware calibration also passed all five arms before
the bounds were assigned. The #381 holdout retains its original
yield and cursor checks. Its separate ares comparison motivated
this timing-focused matrix.

USB wire SHA-256 `ae1d72955b2f178e67ef449d7b9537afab3aaa1c14cd25d81ca92bed9858ca4b`.
USB text SHA-256 `bb0a3a44024dd8ad3218db7bac103e708e8041d479009440e2d85ed31fea6a85`.
Mupen RAM packet SHA-256 `400ba8b90ba6461e54c71274460ceee0bb13ffd33b226fb4e9591e1e878e39b0`.
ares RAM packet SHA-256 `cea70369668f61940fca8301127ea00b14556e7d3c76e298a797b69f25b58a55`.

## Active IMEM overlay before DPC admission

Test 385 was built from source revision `19e4b68` with the pinned SDK.
ROM SHA-256 `2dab11e7d805f77f57da6d27b7a7f6b49f8ca327984abd1f7f05231a74f73fb5`. An NTSC N64 with Expansion Pak and
EverDrive-64 X7 booted the ROM over volatile USB with four neutral
controllers after 5.030 seconds powered off.
The cold batch and targeted `RUN 385` both passed. The 584-row
suite had 210 exact matches, 141 timings
in range, 231 observations and one expected breakpoint.
The known X7 format difference at 139 was the only exception.
The checked-in optical packets use the first cold boot of the same
ROM and matched that boot's USB generations 1, 1 and 2. On that boot
#385 passed the batch and targeted rerun, and the P2 reset-response
check at #541 differed. The independent boot supplied the clean USB
batch and timing table below.
[Standalone schedule](rdp.md#active-imem-overlay-before-dpc-admission)

The table combines three repeats per arm in the cold batch and
three in the targeted rerun. All brackets are CP0 Count from SP launch.

| Arm | Gate | BUSY observed | START witness | NOP END admitted | Raw MI.SP | Raw MI.DP |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Resident | New | 0/6 | 0–275 | 294–750 | 432–988 | 464–1,143 |
| DMA drain | New | 6/6 | 357–388 | 550–619 | 688–723 | 721–830 |
| Immediate fetch | Old | 6/6 | — | — | 0–148 | — |

Both new-gate arms showed START_VALID with END and CURRENT still
at the previous completed range. The NOP-only END advanced CURRENT
and cleared both range-valid bits with MI.DP clear. The final
FullSync produced its own raw MI.DP edge. The immediate-fetch arm
reached the old gate's BREAK without changing the completed DPC
tuple. DMA BUSY was still present at the early raw SP witness.
The transfer then completed with exact data, guards and terminal
cursors. HALT/BROKE is scored on the terminal state after
DMA drain. Raw SP status and the IRQ bracket remain separate.

Pinned Mupen v23 on the same ROM did not expose DMA BUSY in these
arms. The immediate jump executed the new gate and issued START,
then passed the staged DPC controls. It failed the immediate-fetch
expectation.

Sealed ares v15 machine objects passed on the same ROM with the
extended host packet reader. It observed BUSY, executed the old
gate on immediate fetch, and admitted both synthetic ranges after
the drained gate.

The parked Y79 receipts motivate the boundary. They establish a
difference in the terminal state of that audio task. The standalone
fixture tests one explicit IMEM-to-DPC dependency and uses a
synthetic FullSync as its retirement witness.

USB wire SHA-256 `f77e1e8a8e6c528579d287ba8f8eaf49028b8c3903ad3feb0d43adad36698943`.
USB text SHA-256 `dbe1927a1d7aaccbd6ac6125bcd1d64996c3e88d8fa639135561b61c84bf247a`.
Mupen RAM packet SHA-256 `6db5377defebfecfa1be8d897706a3fb30273307f1871e5f49816703c9ca50b8`.
ares RAM packet SHA-256 `80f0ebf12f781850add55d9e2c63a883cbcb4b5d18be8dbf72ee830a1b432921`.

## CPU SP register sampling during graphics work

Test 384 was built from revision `5810754` with the pinned libdragon
SDK. ROM SHA-256
`fe7d3cd21a627fc858f89f73dade9fcad75efd732968af35dda0d2e16035755b`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the ROM
via volatile USB with four neutral controllers after
5.030 seconds powered off. The 583-row cold batch
had 209 exact matches, 141 timings in range,
231 observations and one expected breakpoint.
The known X7 format difference at 139 was the only exception.
Test 384 passed the cold batch and targeted `RUN 384`.
The checked-in screenshots matched USB generations 1, 1 and 2.
[Standalone schedule](rdp.md#cpu-sp-register-sampling-during-graphics-work)

Every arm ran 576 matched slots. The table retains differences
against MI-only sampling for three repeats from each of the cold
batch and targeted rerun. Each trial first subtracts its own release
bracket. Costs include the common MI read and the three sample slots.

| Graphics completion | Sample slots | Slot cost | Raw SP minus MI-only | Raw DP minus MI-only |
| --- | --- | ---: | ---: | ---: |
| Immediate BREAK | Cached loads | 10–11 | −133 to +59 | −444 to +122 |
| Immediate BREAK | MI mask | 25–27 | −143 to +49 | −435 to +13,896 |
| Immediate BREAK | SP_PC / SP_STATUS / SP_PC | 41–49 | −135 to +56 | +142 to +620 |
| Output wait | Cached loads | 10–11 | −113 to +115 | −218 to +221 |
| Output wait | MI mask | 25–27 | −94 to +35 | −200 to +142 |
| Output wait | SP_PC / SP_STATUS / SP_PC | 41–49 | +433 to +611 | +326 to +717 |

For bracketed SP versus MI-mask reads, the immediate-BREAK comparison
was −43 to +47 Count at SP
and −13,322 to +615 Count at DP. With the
output wait, these were +474 to +615
Count at SP and +367 to +721 Count at DP.
Five of six immediate-BREAK DP pairs were +453 to +615 Count.
The sixth had a late MI-mask DP edge, giving −13,322 to −13,245
Count for that pair. It is included in the envelope above.

Idle slot-cost ranges were 9–32 Count for
MI only, 10–83 for cached loads,
25–27 for the MI mask and
41–47 for bracketed SP. Idle arms had
no SP/DP edge or PC change. In the active SP arms all samples saw
the RSP running and none saw SP DMA. The fixed schedule started
within 26 Count of each nominal target.

Pinned Mupen v23 on the exact ROM failed both graphics contexts.
Its observed raw DP brackets were around 21,000 Count and raw SP
around 44,000 Count in both contexts. These edges occurred during
the fixed sampling window, giving wider brackets than the console
edges after the window. The immediate-BREAK SP-versus-MI-mask
contrasts were −16 to +586 Count
for SP and −14 to +587 Count for DP.

The parked Fast3D evidence motivated the separate CPU traffic
controls. The independent fixture uses original scalar work and
a private fill list. Its observed timing bands come from the
standalone hardware runs. A prequalification targeted rerun captured
an MI-mask DP outlier that made its paired SP-sampling contrast
−9,365 to −9,288 Count at DP. The two-of-three assertion keeps the
measured band and the report retains every individual pair.

USB wire SHA-256
`ed29fdb7cf33a0e09049617d7d8007b954bd54407b2a36187dcaf8f7c2c04b12`.
USB text SHA-256
`63ac21cb008eafac04ed75e36f58379c7fdbbfc38b51bf7472ea5c3dfbcbbea8`.
Mupen RAM packet SHA-256
`5db60d2778307fa7bda3ef1294ef3a6bfc0f019d8e5c3784f3644798c5c993e8`.

## Graphics RSP producer clock and output wait

Test 383 was built from source revision `350ff8a` with the pinned
libdragon SDK. A clean build reproduced the qualified ROM with SHA-256
`2415273e73dd48ce5adfc97ba2d48767b88b1be22df49a6b317ed406b7396ceb`.
An NTSC N64 with Expansion Pak and EverDrive-64 X7 booted the ROM over
volatile USB with four neutral controllers. The cold batch and targeted
`RUN 383` passed all four arms. The 582-row batch had 208 exact
matches, 141 timings in range, 231 observations and one expected
breakpoint. The X7 boot-format difference at 139 was the only exception.
All three corrected optical packets matched USB generations 1, 1 and 2.

The hardware intervals include three repeats per arm in the cold
batch and three in the targeted rerun. Each signed contrast subtracts
event brackets within a trial. At the no-wait SP edge, DPC_STATUS was
`0x068` with 2,048 iterations and `0x060` with 8,192 iterations. In
both wait arms it was `0x080`, with CURRENT at the terminal END.
[Standalone workload](rdp.md#graphics-rsp-producer-clock-and-output-wait)

| Loop iterations | Output wait | Release to SIG1 | SP minus SIG1 | SP minus raw DP |
| ---: | --- | ---: | ---: | ---: |
| 2,048 | Bypass | 6,124–6,660 | −417 to +389 | −267,977 to −267,489 |
| 2,048 | Wait | 6,122–6,370 | +267,509 to +267,793 | −161 to +8 |
| 8,192 | Bypass | 24,522–24,817 | −233 to +268 | −267,906 to −267,623 |
| 8,192 | Wait | 24,522–24,816 | +267,531 to +267,892 | −157 to +8 |

SIG1 and raw SP brackets can overlap in the bypass arm because the CPU
reads MI and SP_STATUS separately. The accepted-END and terminal-CURRENT
brackets, raw DP and acknowledgements are retained in the transcript.
The first independent calibration boot also passed all four new arms.
Its layout moved existing timing buffers. The qualified build compacts
the RSP object to preserve those addresses and passed the existing
I-cache, paced FullSync and SP/SI/AI checks.

The exact qualified ROM also ran on pinned Mupen v23 and the
disposable v23 core with the opt-in graphics issue clock. Both used
the selected paraLLEl-RSP, graphics and input binaries. The table
combines the two output modes per length for release to SIG1.
The opt-in clock moved the producer intervals toward hardware. Both
emulator builds still failed the producer and output-wait checks.
The wait arm's SIG1-to-SP interval was 872–1,047 Count across lengths
on sealed v23 and −144 to +1,599 with the opt-in core.

| Iterations | N64 | Sealed v23 | v23 graphics issue clock |
| ---: | ---: | ---: | ---: |
| 2,048 | 6,122–6,660 | 967–1,419 | 3,038–3,189 |
| 8,192 | 24,522–24,817 | 6,005–6,159 | 18,420–18,574 |

The detached original and clipped Fast3D measurements motivate
separating fixed producer work from the output wait. The fixture uses
its own scalar loop and private RDP list, with no SP DMA in either arm.
Acceptance windows come from the standalone N64 capture.

USB wire SHA-256
`eda433105cfcc4990b998ae24e4e95793a4bf953c45d999a89c92a50e9dca28d`.
USB text SHA-256
`fb2e455f3b5bcfbd89203b79ff62551b2458e9b65c8cb07e6e21735085dfd63f`.
Sealed v23 RAM packet SHA-256
`6fb6a359cc8fa45b9b298a5ac796c16f282ed434be0486a60f84863e6b79d23b`.
Opt-in clock RAM packet SHA-256
`2e597a803c09abb618b2050aca1baa91ea69e207316e2916979c3d11bfd49330`.

## Fixed audio dispatch across a graphics yield deadline

Test 382 was built from source revision `d8c8076` with the pinned
libdragon SDK. ROM SHA-256
`053fa206a864dedceab4856f06c94bfceb2650fa75e31b85f5d056a42f086238`.
An NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted the ROM
over volatile USB after 5.030 seconds powered off with four neutral
controllers. The 581-row batch had 207 exact matches, 141 timings in
range, 231 observations and one expected breakpoint. The known X7
format difference at 139 was the only exception. Test 382 passed
the cold batch and targeted rerun. All three checked-in optical
packets matched USB generations 1, 1 and 2.

The table covers three repeats per arm from each of those two runs.
Absolute brackets are CP0 Count from launch. The signed column is
computed from the release and raw SP brackets within each trial.
[Standalone schedule](rdp.md#fixed-request-graphics-preemption)

| Graphics work | Second request check | SET_SIG0 write | Second audio release | Raw final graphics SP | Audio release minus final SP |
| --- | ---: | ---: | ---: | ---: | ---: |
| Short | 20,003–20,146 | — | 36,010–36,054 | 18,662–19,041 | +16,995 to +17,383 |
| Long | 20,064–20,212 | 20,136–20,197 | 36,009–36,021 | 46,638–46,721 | −10,712 to −10,619 |

The long arm's second graphics yield was visible at 30,937–31,022
Count. The short arm had already submitted its list when the CPU
checked the second request. DPC_STATUS was `0x060` or `0x068` with
both range-valid bits clear. In the long arm the cursor was still
at the empty range and STATUS was `0x0a8`. The independent END
acceptance brackets were 18,646–18,792 Count (short) and
46,646–46,751 (long). Raw MI.DP arrived at 287,143–287,407 and
314,920–315,084 Count respectively.

Pinned Mupen v23 on the exact ROM dispatched both audio tasks,
with its second release at 36,008–36,045 Count. The short arm's
signed interval was +22,453 to +22,538 Count. The long arm's CPU
read back SIG0 after writing it. Graphics reached its final PC
with SP_STATUS `0x2c3` and no second yield. The second audio release
followed final SP by +14,375 to +14,512 Count. Both arms failed the signed
timing check. The Castle Grounds observer separately showed the
second audio task dispatching on both selected emulators after
graphics final SP, while it preceded final graphics SP on N64.
The fixture uses original work and independently measured
acceptance windows.

Two integration builds with the unaligned overlap sampler passed
382 but reported about 303 kB at the first SI milestone in 1024
and failed its SP timing and progress checks. Aligning the overlap
sampler to a 32-byte instruction-cache line restored about 381 kB
and passed 1024 with its existing windows. The paced-list and DMA
buffer addresses also match the earlier qualified layout.

USB wire SHA-256 `cbb6b95c163d471d69bf4452f96b6f773637d35d35396362f9da5e040951a8e5`.
USB text SHA-256 `e53e28740c9775ea7edbdb3f0e9b6fbc389fe6e6603e7c9925f1b42f501250d1`.
Mupen RAM packet SHA-256
`a7b8a2804fac3229042025faf7235fe530a1a469cd8b83fcb0fafe556689e96b`.

## Graphics RSP yield and RDP drain

Test 381 was built from source revision `3440bc5` with the pinned libdragon
SDK. ROM SHA-256 `0d8449be1596f4a164ac90cfcfca6d4fd0088056314d0f37df4c398ad64f724e`.
The NTSC N64 with Expansion Pak and EverDrive-64 X7 cold-booted over
volatile USB after 5.030 seconds powered off with four neutral controllers.
The 580-row batch had 206 exact matches, 141 timings in range,
231 observations and one expected breakpoint. The known X7 format
difference at 139 was the only exception. Test 381 matched in the cold
batch and targeted `RUN 381`. The three corrected screenshots were
visually checked and their optical packets matched USB generations
1, 1 and 2.

The table includes three repeats per arm in the cold batch and three in
the targeted rerun. Absolute brackets use CP0 Count since launch. The
last two columns subtract the two events' brackets within each trial.
[Schedule and acceptance windows](rdp.md#graphics-rsp-yield-and-rdp-drain)

| Yields | Accepted END | Terminal CURRENT | Raw final SP | Raw DP | Raw DP minus final SP | DP ACK minus final SP ACK |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 18,524–18,852 | 18,543–19,040 | 18,566–19,011 | 287,021–287,283 | +268,051 to +268,581 | +268,065 to +268,283 |
| 1 | 22,226–22,384 | 22,245–22,681 | 22,219–22,700 | 290,683–290,806 | +267,996 to +268,509 | +268,029 to +268,144 |
| 2 | 25,762–25,900 | 25,781–26,227 | 25,762–26,245 | 294,223–294,318 | +268,046 to +268,494 | +268,055 to +268,118 |

At END acceptance, CURRENT ranged from 72 bytes short to already
terminal. At raw DP it was terminal and DPC_STATUS was `0x080`.
Launch AI_LEN was `0x1f0` throughout. It was `0x1a8`–`0x1c0`
at final SP and `0x0d0`–`0x0e0` at DP. Graphics yielded with
SP_STATUS masked to `0x3c3` and resumed at `0x55c`. Audio completed
with `0x043` and final graphics completed with `0x243`. Each ACK cleared
its own pending bit. Release to a graphics yield was 6,112–6,241 Count.
Audio release to MI.SP was 3,038–3,131 Count. An independent cold boot
before rebasing the same fixture onto the PI changes measured a raw
drain tail of +267,945 to +268,580 Count across its batch and rerun.

On the exact landing ROM, pinned Mupen v23 delivered the requested
yield/resume sequences. It completed the graphics releases early and
failed the raw drain range in all three arms. Raw DP minus final SP
was −330 to +330 Count with no yield, −2 to +704 with one yield, and
−3 to +657 with two yields. Its corresponding signed ACK brackets
were −237 to −86, +375 to +406 and +352 to +383. The ares v15
attempt on the pre-rebase ROM reached the later AI DAC measurement
without yielding a verified test-381 packet.

The Castle Grounds receipts motivated the yield controls and separate
drain measurement. They record kernel service after acknowledgement.
The fixture uses guest-issued SIG0 requests, its own audio companion,
and a private eight-draw list. It uses polling to service MI. The
acceptance windows use standalone hardware timings.

Landing USB wire SHA-256
`34863a7f23910cb22bb1710275eacfc5e561377c8bf52ad98b900debe091cbe5`.
USB text SHA-256
`600ca76f56240178afee510a39e2561ebf3fa3731cae04a8c9659652caf1c7c9`.
Mupen RAM packet SHA-256
`e51574df07f8ef481b47e14cda99d8562d6ec0eb65b3b8d7ecd5c8e8dce9b7e0`.

A later ares v15 replay selected #381 through its ordinary results menu
on the exact qualification ROM and passed all nine trials. Terminal
CURRENT and the requested yield counts matched. The resulting raw
DP-after-final-SP bracket was +318,770 to +318,907 Count, **+50,189
to +50,911 Count** against the qualified N64 envelope. The follow-up
fill matrix #386 varies rectangle count and area independently.
The menu replay receipt SHA-256 is
`05e8a2306f9408c8141dcc4ddee13d824822ae1170bc3dd8c22867e34f90a969`.

## PI entry drain and INFO timing bounds

### Landing integration on current main

The landing integration was clean-built on `a884fef` with the pinned SDK;
its displayed source build ID was `d988dc1`. ROM SHA-256
`bab4c79f2528f027354e8d3fce2ee7445f99a07b29aab3d88bb4498686902f9a`.
The NTSC N64, Expansion Pak and EverDrive-64 X7 loaded the ROM over
volatile USB after 5.030 seconds powered off with four neutral controllers.
The cold batch completed all 579 rows with 205 exact matches,
141 timings in range, 231 observations and one expected breakpoint.
Only the known X7 format difference at 139 remained. No rows were skipped,
pending or missing, and there were no unexpected faults.

ID 600 passed cold, in a full runtime `ALL` batch, and in all 26 explicit
reruns: twenty with four controllers before `ALL`, one after `ALL`, and
five after switching to P1 alone. INFO 539 and reset/identify 544 passed
with both controller layouts. All 34 complete generations had no other
exceptions. The runtime batch recorded 139 timings and 233 observations;
the two paced-FullSync rows become observations after display startup.
The earlier runtime failures documented below did not recur in this
integration. The console was powered off, neutral playback restored,
and the shared queue released normally.

The three checked-in ordinary-view captures come from this clean run.
All were visually checked, and their optical packets matched USB
(generations 1, 1 and 2). The cold transcript passed
`tools/check_text.py --rows 579 --allow-everdrive-boot 139`.
Wire SHA-256
`eaefdc598ed03c6c7f27bef1216e3b4a2f6dd81a1685e118e70b30dc2b5acf62`;
text SHA-256
`89ac35a0ef9670bf83808e568fbaf37ea50c1424bfdf59b6278caa0cd828db2d`.

An earlier incremental integration build retained objects compiled with
pre-rebase flags. That diagnostic ROM (`c957dda8…bfb8e75`) moved the
paced FullSync buffers by 8 KiB and failed timing 378. A clean rebuild
restored their qualified addresses; the final integration passed 378
without changing its timing bounds. That diagnostic capture is retained
separately from the qualifying run.

### Earlier control comparison

The PI ownership and INFO range changes were built on `e97983e` with the
pinned libdragon SDK. ROM SHA-256
`e3eb87d3f8240730cd89d02e738076e0e7f3af5f181cbb52c3399e71f16705e9`.
The shared console queue supervised both the candidate and baseline runs.
Each used the NTSC N64, Expansion Pak, EverDrive-64 X7 volatile USB loading,
and a 5.030-second power-off interval with four neutral Teensy controllers.
This validates the local X7 setup; the user-reported JP console and 64drive
were not available for this run.

The candidate cold batch completed all 576 rows: 202 exact matches,
141 timings in range, 231 observations, one expected breakpoint, and the
known X7 boot-format difference at 139 (format bits 2 rather than 0).
There were no skips, missing observations, out-of-range timings,
unexpected faults or pending rows. The cold transcript passed
`tools/check_text.py --rows 576 --allow-everdrive-boot 139`.

ID 600 matched zero on the cold boot, in a full runtime `ALL` batch, and
in all 26 explicit USB reruns. The explicit reruns comprised twenty with
four controllers before `ALL`, one after `ALL`, and five after switching
the fixture to P1 alone. All 34 result generations were complete.
USB round trips for IDs 24 and 524 also completed.

INFO 539 and reset/identify 544 passed in the cold batch, the full runtime
batch, and targeted reruns with four controllers and P1 alone. The INFO
brackets exercised both the early and slower four-controller groups.
The following spans include the cold, runtime and targeted cohorts, with
repeated publication of an unchanged cohort counted only once.

| Command | Responding controllers | Poll-bracket endpoint span, Count | Accepted range |
| --- | ---: | ---: | ---: |
| INFO | 4 | 77,394–77,689 | 77,330–77,826 |
| INFO | 1, P1 | 75,330–75,361 | 75,021–75,487 |
| Reset/identify | 4 | 76,674–76,741 | 76,610–76,821 |
| Reset/identify | 1, P1 | 75,066–75,121 | 75,021–75,247 |

The extra runtime `ALL` batch was not a clean full-suite qualification:
854 measured 780 against 710–726, 856 measured 100,032 against
74,624–81,824, and 1022 returned failure bit 25 (`0x02000000`).
All three passed in the candidate cold batch. Their cause remains open.

An unmodified `e97983e` control, built with the same SDK and Git build
identifier, ran the same command sequence. Control ROM SHA-256
`81962facb9dbfb9cb8b1b95b5050efbd99638dff504092fdd6b3aa1ed53d1b31`.
Its ID 600 passed cold but skipped all 26 explicit reruns and the runtime
`ALL` execution with reason 1. The control reproduced the runtime failures
at 854, 856 and 1022 with identical result values, establishing that these
failures also occur without the PI and INFO changes. Its cold batch also
recorded the old INFO-range failure and a separate 1024 bitmap
`0x00820820`; the candidate cold batch passed 1024.

The three refreshed ordinary-view screenshots were visually checked, and
their checksummed packets matched USB generations 1, 1 and 2. Earlier
photo-mode captures retain their original qualification. Both hardware
jobs released normally after powering off and restoring neutral playback.

Candidate USB wire SHA-256
`14a94dc615fb54ec02782fe20e563b5d5d745c94168ab91450c6e724efe9d6fd`;
decoded transcript SHA-256
`825cf44225654489c87221fb45ae5643b9e3d97cb0a79cbef1a7c8199b60454d`.
Control USB wire SHA-256
`4f3489f998376f8422f4621c8e6e2887866b1989795e407f96c20039b6074a8c`.

## AI FIFO, prior DP and SI ordering

Tests 1025 and 1026 were built from a source archive with the pinned
libdragon SDK. ROM SHA-256 `d271a8a2d4587a7a52b11147cb36dcaa7793783262d22b57e445005ed853d87f`.
The NTSC N64, Expansion Pak and EverDrive-64 X7 booted the same ROM
with four neutral controllers and with all controllers absent. Both
rows passed the full batches and targeted reruns. The 579-row
four-controller batch retained the known X7 and controller-fixture
exceptions at 139 and 539. All three corrected optical packets
from the four-controller retry matched USB. A separate build measured the
test 380 successor FullSync at 10,997–11,179 Count. Its upper
acceptance limit is 11,500 Count to cover that observed spread.

Both arms used the same AI queue and SI packet. Prior MI.DP was
visible and separately ACKed before SI issue in the outstanding
arm. The drained arms had no DP edge in the measurement window.
The table retains launch-relative CP0 Count across three pairs
from each cold batch and each targeted rerun.
[Test schedule](si.md#audio-fifo-prior-graphics-and-si-ordering)

| Controllers | Prior DP | Raw DP | SI issue | Raw MI.SI | SI software service | Issue to raw MI.SI |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Four | Drained | — | 8,232–8,267 | 64,220–64,288 | 64,293–67,105 | 55,975–56,056 |
| Four | Outstanding | 2,716–2,794 | 8,238–8,294 | 64,241–64,342 | 64,273–66,697 | 55,992–56,073 |
| None | Drained | — | 8,232–8,265 | 55,206–55,254 | 55,284–58,398 | 46,949–47,014 |
| None | Outstanding | 2,729–2,797 | 8,237–8,291 | 55,219–55,327 | 55,251–57,936 | 46,966–47,064 |

Outstanding-minus-drained SI latency was −64 to +98
Count with four controllers and −48 to +98 with none.
Pinned Mupen v23 on the same ROM observed the outstanding DP edge
at 0–132 Count and failed the qualified DP interval.
The raw reports retain MI bits, both ACKs and the service brackets.

Selected ares v15 reached all three pairs on the exact ROM after
extending the host packet reader's frame limit. Its machine objects
were the sealed versions. The raw outstanding DP bracket was
+3,436 to +3,472 Count, or **+642 to +756 Count** against the
four-pad N64 envelope. The corresponding Mupen deviation was
−2,794 to −2,584 Count. These signed bounds subtract the
hardware upper edge from the emulator lower edge and the hardware
lower edge from the emulator upper edge. Ares passed the guest
assertion, and its paired SI latency difference (−58 to +58 Count)
was within the hardware spread. The receipt SHA-256 is
`a25610fc008d23bfba0d8fb77f1d9909cf01202318831639380f022098b37416`.

### Y79 game observer controls

The Y79 game observer on selected ares v15 and N64 used the same
diagnostic ROM, controller movie and EEPROM seed. Both selected the
lower audio list at `0x1d0500` with length `0x9e8`. At StartGo the
N64 had prior graphics outstanding (DPC_STATUS `0x168`) and serviced
DP at +19,953 Count. Ares started with DPC idle (`0x080`) and
recorded no DP service through the sixth-VI freeze.

| First PIF read | N64 | ares v15 |
| --- | ---: | ---: |
| Issue bracket from StartGo, Count | +91,173 to +91,174 | +61,472 to +61,473 |
| SI callback from StartGo, Count | +155,559 | +125,775 |
| Issue to callback, Count | 64,385–64,386 | 64,302–64,303 |
| RSP PC at callback | `0xe8c` | `0x008` |
| Kernel SP / DP deliveries through freeze | 4 / 2 | 2 / 0 |

The decoded trigger bytes matched. The ares read issued about 29,701
Count earlier, with only 83 Count between the midpoints of the two
issue-to-callback intervals. The selected Mupen v23 comparison also
showed DPC idle at StartGo and earlier SI issue, with a different
audio bank. The hardware used an EverDrive warm launch and ares used
a cold frontend boot. The matched bank and size leave the synthesized
audio bytes and the earlier game execution open.

These comparisons motivate both #1026 arms even when the audio bank,
list length and decoded controller bytes match. The standalone guest
fixes the AI FIFO, SI packet and SI issue schedule, and varies prior
graphics state. Its acceptance
windows use standalone N64 measurements. Game receipt SHA-256 values
are `16a65b91f078befe6afbe62ddb7c08d4e03f5119052a8e98b50f3babf77c52cc`
for ares v15 and
`6288f2996386941b4fd59cd7416be692a374ea933a15a069203d75d1f1c240e4`
for Mupen v23.

## RSP branch completion at two CPU polling cadences

Test 1025 retains its original RSP instruction bodies and path
checksums. On console, every matched taken-minus-untaken bracket
fit the accepted interval at both cadences. Spacing the CPU reads
widened the observed brackets. The table gives CP0 Count across
both controller configurations.
[Test body and acceptance ranges](rsp.md#scalar-addiu-to-branch-issue-timing)

| CPU status polling | HALT bracket width | BEQ taken minus untaken | BNE taken minus untaken |
| --- | ---: | ---: | ---: |
| Tight | 33 | +1,474 to +1,565 | +1,494 to +1,566 |
| 96 Count minimum | 117 | +1,411 to +1,649 | +1,411 to +1,649 |

The exact experimental Mupen bundle from the earlier taken-branch
trial was rebuilt and hash-verified. Its flag-off completion
intervals overlapped zero for both cadences. With the flag on, its
taken-minus-untaken result was +3,045 to +3,137 Count
with tight polling and +1,616 to +1,854 with spaced polling.
The scheduler's CPU-visible result is sensitive to the polling
cadence on this ROM. The earlier direct issue-clock experiment and
full-ROM receipt have SHA-256
`fe2908b7d9d741721746f1970db6d9bc00bb82d3de6879b20d5eb1c29d13c369`.

Four-controller raw USB SHA-256 `72be61307a147875b5eaf3d688d35e6006752775b6dc4c217a5667d6cb30769f`.
No-controller raw USB SHA-256 `352210a456e9c728b85adc221146a91e6a3e4b216fa03c5e1d282eb3919fd77f`.
Selected Mupen packet SHA-256 `0bd0eaddf17cc662154edf2281df89d577042cf08c67f09b03b64227b13a6453`.
Experimental Mupen control SHA-256 `04bd8507b9107309c5b28db3b5c9de1f34846e62df45e9dea3902b1830eaac6c`.
Experimental Mupen taken flag SHA-256 `4bbb32736c6afa58750f25dd238ad779406ee99edc8ad8df7f0aaf55c2af0a3f`.

## RSP scalar ADDIU to branch issue timing

Test 1025 was built with the pinned libdragon SDK from a source archive.
ROM SHA-256 `a00b7c75507ffbbb8356b73c13276c751cbfdfb973cca390d3c1db803e37ba1b`.
The NTSC N64 with an Expansion Pak and EverDrive-64 X7 loaded it
over volatile USB after 5.028 seconds off with four neutral controllers
and 5.030 seconds off with none. Each cold batch and targeted
rerun contributed four repeats per case. All three corrected optical
packets matched USB. The four-controller batch retained the known
X7 and controller-fixture exceptions at 139 and 539.

Every body executed 2,048 iterations at the same VI phase with DMA
idle. The terminal PC and path checksums matched. The table includes
both controller configurations, the cold batches and targeted reruns.
All entries are CP0 Count brackets. The signed contrasts subtract the
independent register arm within each repeat.
[Test body and acceptance ranges](rsp.md#scalar-addiu-to-branch-issue-timing)

| Case | Adjacent | Separated | Independent | Adjacent minus independent | Separated minus independent |
| --- | ---: | ---: | ---: | ---: | ---: |
| BEQ untaken | 18,422–18,482 | 18,421–18,462 | 18,421–18,462 | −37 to +57 | −39 to +38 |
| BEQ taken | 19,956–19,997 | 19,956–19,996 | 19,956–19,997 | −41 to +38 | −37 to +38 |
| BNE untaken | 18,422–18,462 | 18,421–18,461 | 18,421–18,460 | −38 to +40 | −37 to +36 |
| BNE taken | 19,957–19,996 | 19,957–19,997 | 19,956–19,997 | −37 to +37 | −38 to +41 |

Taking the tested branch added +1,474 to +1,573 Count for BEQ and
+1,496 to +1,575 for BNE across the paired arms. The dependency
contrasts remained within the CPU polling uncertainty. This schedule
resolves a taken-branch cost and no additional adjacent ADDIU cost.

Pinned Mupen v23 completed all path checks in 5,023–5,101
Count and missed the absolute hardware timing bands. The identical
disposable 128-op bundle from the earlier DMA onset experiment was
rebuilt and hash-verified, then ran this standalone ROM with the
dependency flag off and on. The table gives ranges over the four
repeats for each case.

| Case | Trial off, adjacent | Trial on, adjacent | Trial on, separated | Trial on, independent |
| --- | ---: | ---: | ---: | ---: |
| BEQ untaken | 17,732–17,828 | 17,751–17,828 | 17,732–17,769 | 17,733–17,769 |
| BEQ taken | 17,732–17,769 | 17,751–17,787 | 17,732–17,769 | 17,732–17,769 |
| BNE untaken | 17,732–17,769 | 17,751–17,787 | 17,732–17,769 | 17,732–17,768 |
| BNE taken | 17,732–17,769 | 17,751–17,787 | 17,732–17,769 | 17,732–17,769 |

Both experimental arms missed the standalone timing bands. On the
earlier onset ROM the flag substantially delayed BUSY. With this ROM
it shifted the experimental adjacent arm by about 18 Count in warm
repeats. The physical timing bounds apply to this instruction body.
The earlier BUSY results also include DMA
admission and scheduling.

The earlier onset receipt `wrapping-dmem-onset-addiu-branch-01.json`
has SHA-256 `02b0b7cc19cdca35bb98aaa99984617ba46474ef1af8e6e133086081b4a73499`.
Four-controller raw USB SHA-256 `35bb848df437c5046add323c70b05c8daee9d3ce0b1b8abeb44aa6230dd6bfaf`.
No-controller raw USB SHA-256 `c26c262ff4a7cba88e9f66c416028a5840677a031ffa17de20b5930accbaa496`.
Selected Mupen packet SHA-256 `0bcb7d946e155169b546b90f6d186f90282b969f952b6fda0a4d80f5b0c2a44f`.
128-op control packet SHA-256 `f7fec0f9ed91b315b274ed234fa5b96126f5ce10f6f9aea5a64692049e960e2c`.
128-op flag packet SHA-256 `6d8bfa2b859d3fad657cf869057ac2437100610d883699a84ceeea7a38fe2fcb`.

## One-entry VI queue across a graphics wait

The source archive ROM used the pinned libdragon SDK.
ROM SHA-256 `2e38addcc691ce820895bee70572d7655d87ab71f70abcd566a3335979dd86d3`.
The NTSC N64 with an Expansion Pak and EverDrive-64 X7 loaded it
over volatile USB after 5.030 seconds off with four neutral controllers.
The full batch and targeted RUN 380 passed and supplied six pairs.
The 577-row batch retained the two known X7 and controller-fixture
exceptions at 139 and 539. All three optical packets matched USB.

Both arms entered the graphics wait with the first VI token in
the one-entry queue and removed that same token after the wait.
The outstanding arm handled the next VI while the slot was full
and dropped its notification in every sample. The drained arm
received its posted completion, freed the slot and accepted the
next VI in every sample. Raw MI.DP, CPU ACK, software post and
receipt are separately timestamped. [Test schedule](rdp.md#one-entry-vi-queue-during-graphics-wait)

| Prior work | Graphics wait Count | Prior END to raw MI.DP | Raw MI.DP to receipt | Software post to receipt |
| --- | ---: | ---: | ---: | ---: |
| Outstanding | 8,987–10,758 | 8,864–10,661 | 136–244 | 13–33 |
| Drained | 5–8 | 8,855–10,661 | 766,783–768,592 | 766,661–768,416 |

| Prior work | First VI | Next VI | Raw MI.DP | DP ACK | Software post | Software receipt |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Outstanding | 500,341–500,510 | 1,283,891–1,284,090 | 1,286,936–1,288,735 | 1,287,091–1,288,836 | 1,287,112–1,288,857 | 1,287,126–1,288,889 |
| Drained | 500,396–500,510 | 1,283,922–1,284,077 | 509,507–511,320 | 509,662–511,421 | 509,683–511,442 | 1,278,096–1,278,115 |

The second table uses launch-relative Count. Pinned Mupen v23
ran the same ROM and returned from the outstanding wait in
144–265 Count. Its queue stayed full and returned the first token
before the next VI, with zero dropped notifications during the wait.
The prior retrace-deadline arms still passed on the N64. With late
construction and prior work outstanding, their signed slack was
−1,237–−907 Count.

The Castle Grounds probe and control each authenticated 6,820 reports.
At the six shared three-field intervals, the N64 prior-graphics wait
entered with busy DPC and an empty graphics completion queue,
lasted 687,847–758,631 Count and crossed one handled VI with the
one-entry VI queue still full. Mupen v23 and ares v15 already had the
graphics message queued at those waits and crossed no handled VI.
Game script duration and the graphics producer, renderer and IRQ
contributions remain separate questions. The Accu64 ranges come
from private lists and synthetic notification slots.

Authenticated physical pair SHA-256 `7823145b0e61ca1852e2843c7dcf3bd428bd151953ef7f427f5199c35f548a35`.
Comparison receipt `camera-q2404-scene-native-cross-01.json`
SHA-256 `25b614bd4313902a34c7775e104ad27e0899628a778f654eba0f7fddc39d7a9c`.
Standalone hardware raw USB SHA-256 `62fb23675c78e04f2c41bb3616a535f1a6f1cf1c0f39eaa9bbebe804a531ff5a`.
Standalone Mupen packet SHA-256 `2aea73839acc217eb8f3b21e1d278047ae1669e4a25806c79ad8392dc61a608b`.

## Second retrace deadline with a graphics handoff

ID 380 was built with the pinned libdragon SDK from a source archive.
ROM SHA-256 `73826e26a327f2fff3abc6a2e3b4acef9df9671f4d23b809670a5bcb144dca89`.
The NTSC N64 with an Expansion Pak and EverDrive-64 X7 loaded it
over volatile USB after 5.029 seconds off with four neutral controllers.
The cold full batch and targeted RUN 380 each contributed three pairs
per mode. The 577-row batch had 203 exact matches, 140 timings in range,
231 observations and one expected breakpoint. The X7 format result
at 139 and early controller-fixture timing at 539 were the exceptions.
All three corrected optical packets matched USB.

Each construction finished before the second edge. In the late arm
with prior work outstanding, the next list was ready before the old
FullSync raised MI.DP. The second wait armed after the nominal
deadline and observed the following field in all six samples. Both
controls caught the nominal deadline. The table retains Count ranges
over the cold and targeted runs. Queue wait includes preparing START
and the measured handoff through the next END.
[Test schedule and acceptance windows](rdp.md#second-retrace-deadline-with-a-graphics-handoff)

| Prior work | Schedule | CPU construction | Ready to next END | Signed deadline slack | First VI to selected second VI |
| --- | --- | ---: | ---: | ---: | ---: |
| Prior outstanding | Early | 6,255–6,668 | 3,525–3,596 | +22,050 to +22,843 | 783,476–783,556 |
| Prior outstanding | Late | 6,215–6,320 | 3,527–3,599 | −1,128 to −934 | 1,567,005–1,567,090 |
| Prior drained | Early | 5,007–5,060 | 75–93 | +27,492 to +27,632 | 783,488–783,567 |
| Prior drained | Late | 4,968–5,035 | 75–117 | +3,616 to +3,843 | 783,492–783,570 |
| CPU only | Early | 5,007–5,077 | — | +27,497 to +27,660 | 783,493–783,574 |
| CPU only | Late | 4,987–5,054 | — | +3,681 to +3,843 | 783,490–783,559 |

| Prior work | Schedule | First VI | Raw second-field edge | Selected second VI | Prior raw MI.DP | Next raw MI.DP |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Prior outstanding | Early | 500,345–500,499 | 1,283,862–1,284,024 | 1,283,862–1,284,024 | 1,261,003–1,261,300 | 1,270,542–1,270,982 |
| Prior outstanding | Late | 500,448–500,499 | 1,283,990–1,284,030 | 2,067,504–2,067,554 | 1,284,816–1,284,898 | 1,294,327–1,294,422 |
| Prior drained | Early | 500,447–500,499 | 1,283,984–1,284,026 | 1,283,984–1,284,026 | 509,446–509,548 | 1,265,785–1,265,893 |
| Prior drained | Late | 500,448–500,499 | 1,283,974–1,284,029 | 1,283,974–1,284,029 | 509,447–509,498 | 1,289,579–1,289,744 |
| CPU only | Early | 500,447–500,499 | 1,283,992–1,284,029 | 1,283,992–1,284,029 | — | — |
| CPU only | Late | 500,469–500,499 | 1,283,988–1,284,028 | 1,283,988–1,284,028 | — | — |

The edge table uses launch-relative Count. Raw MI.DP bracketed both
FullSync events separately from their CPU ACKs. In the late outstanding
arm, the list was ready 2,543–2,679 Count before the deadline.
Prior END to raw MI.DP took 9,690–9,770 Count.
Pinned Mupen64Plus v23 ran the same ROM with the same neutral-controller
configuration. The late outstanding arm had +4,351 to +4,424 Count
of positive slack and caught the nominal second edge. Its prior DP was
already acknowledged before construction finished.
Hardware raw USB SHA-256 `3e4628f2916609444b390e970e8cd0c267b890952dc84d8a8df68dd813a6c4d0`.
Mupen packet SHA-256 `c8b99d6934c94029f09c570ccb4dfea13715e948188c6af0d4656c945fc77bd6`.

The Castle Grounds comparison motivating this fixture matched all 130
P1 words in two dense physical windows. The console recorded extra
fields while default ares v15 maintained two retraces per poll. The
game's level-processing, prior graphics and VI waits remain separate
candidate intervals. The standalone schedule and timing windows were
measured on Accu64's own lists and buffers.
The observer receipt `camera-q2404-audio-phase-castle-opening-01.json`
has SHA-256 `469db38da8840bb6e6e34d72cb5895d658a4f492912da313bfb24dde02446a86`.

## RSP DMA onset with matched startup loops

Test 1024's onset runs were integrated on top of `ad07283` with the
pinned libdragon SDK. The source archive build used the CRC1 identifier.
ROM SHA-256 `e01afacd4ee6c399c5aec2660ba9165ace7c95a48e5356db03e96277b60e74f6`.

The NTSC N64 with an Expansion Pak and EverDrive-64 X7 loaded the same
ROM over volatile USB after 5.030 seconds off with four neutral
controllers and 5.027 seconds off with none. Each cold batch and targeted
USB rerun supplied three matched pairs. IDs 1020 and 1024 passed with both
controller configurations. The four-controller batch had 202 exact
matches, 140 timings in range, 231 observations and one expected breakpoint
over 576 rows. The X7 format result at 139 and early controller-fixture
timing at 539 were the four-controller exceptions. Only 139 remained in
the no-controller batch. The three corrected optical packets matched USB.

The numbers below are launch-relative CP0 Count. The cursor observation
bracket reaches from the last unconfirmed observation to the end of the
first matching busy source/local sample. The confirm sample column gives
the actual time of that positive sample. Both include guest MMIO traffic.
[Test schedule and acceptance ranges](si.md#matched-dma-onset-runs)

| Controllers | Loop iterations | CPU HALT release | HALT clear | First BUSY | First progress bracket | Confirm sample |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Four | 2,048 | 0–6 | 0–169 | 6,142–6,184 | 6,142–6,502 | 6,244–6,502 |
| Four | 4,096 | 0–6 | 0–66 | 12,283–12,326 | 12,283–12,495 | 12,387–12,495 |
| None | 2,048 | 0–6 | 0–169 | 6,142–6,183 | 6,142–6,502 | 6,244–6,502 |
| None | 4,096 | 0–6 | 0–66 | 12,283–12,324 | 12,283–12,495 | 12,387–12,495 |

| Controllers | Signed BUSY shift | Signed progress shift |
| --- | ---: | ---: |
| Four | +6,099 to +6,184 | +5,781 to +6,353 |
| None | +6,100 to +6,182 | +5,781 to +6,353 |

The signed shifts are the paired long-minus-short brackets. Doubling the
startup loop shifts visible DMA onset by roughly 6,144 Count. RD_LEN
retirement and the first RDRAM bus grant were outside the observer.
Separate quiet launches retained the same phase and descriptor while
omitting the early MMIO reads.

| Controllers | Loop iterations | Bytes at +16,384 | Bytes at +32,768 | Bytes at +45,056 | First slope | Second slope |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Four | 2,048 | 88,152–88,280 | 227,656–227,912 | 332,928–333,176 | 8.515–8.531 | 8.566–8.569 |
| Four | 4,096 | 35,520 | 175,280 | 280,544 | 8.531–8.532 | 8.565–8.565 |
| None | 2,048 | 88,152–88,280 | 227,656–227,912 | 332,928–333,176 | 8.514–8.531 | 8.566–8.569 |
| None | 4,096 | 35,520 | 175,280 | 280,544 | 8.531–8.532 | 8.565–8.565 |

Slopes use the quiet sample time midpoints in payload bytes per Count.
Pinned Mupen v23 ran the same ROM with four neutral controllers. It showed
HALT clearing and completed the payload checks in both startup-loop arms.
Both first-BUSY and active-cursor observations were missing, including at
the quiet checkpoints.
Guest packet SHA-256 `38f9d0dd45cf6702ae589127361bc87e48c7d2eb234b33de58b23bd5eaf2f44c`.
Four-controller raw USB SHA-256 `1c4b2fe50b78aaff66ec6bfb9bc53b9492ffbc04f7ad41613bddb7609f5d5483`.
No-controller raw USB SHA-256 `c3a021602be24e62194089dce660a7864907bbf4740c7a11247e3e90408d31ed`.

The skip-8 progressive prototype on the earlier `d1bb1984` ROM reproduced
SI-before-SP with DMA busy at SI. Sealed v23 gave SP before SI.
The prototype still completed #1024 about +5,800 Count after SI.
The earlier four-controller console ranges for #1024 were
+16,362–16,758 Count with AI idle and +16,618–16,812 Count with the
FIFO active. The #1020 drained-DP arm measured +17,676–17,902 Count.
The prototype passed that arm and began the outstanding-DP arm with
DPC already idle. The checkpoint lead near 78 kB in #1024 motivated
measuring onset separately from slope. The slope and signed FIFO
comparisons use the #1024 samples.
The holdout receipt `wrapping-dmem-accu64-overlap-01.json` has SHA-256
`89a40cf2f51441d81aea046a94ff0e84e7ac2179714bd482a3b9a307ea7a8853`.

## SP DMA progress and normal completion with an AI FIFO

Test 1024 was integrated on top of `8b1294e` using the pinned libdragon
SDK. The source archive build used the CRC1 identifier.
ROM SHA-256 `d1bb19849ffec578e6be02b76519758f30e4548392eec046d62756abdd152b62`.

The NTSC N64 with an Expansion Pak and EverDrive-64 X7 loaded the same
ROM over volatile USB after 5.030 seconds off with four neutral
controllers and 5.021 seconds off with none. The cold batch and
targeted USB rerun contributed three pairs each per configuration.
Rows 277–278 and 1020–1024 passed in both configurations.
The four-controller batch completed 576 rows with 202 exact matches,
140 timings in range, 231 observations and one expected breakpoint.
The X7 format difference at 139 and early controller-fixture timing at
539 were the four-controller exceptions. Only the X7 format difference
remained in the no-controller batch. All three corrected optical packets
matched USB.

Both arms launched at VI halfline 192 with DPC drained. AI_LEN at
launch was zero in the idle arms and `0x1f0` with
the active FIFO. The FIFO remained busy and full at the fixed
checkpoints. At MI.SI both SP status reads showed BUSY and the SP
cursors matched progress inside the first descriptor. MI.SP came
later with terminal status `0x301` and both payloads verified.
Count brackets below include the polling interval. Payload progress
is from the earlier source cursor in each bracket.
[Test schedule](si.md#sp-dma-progress-and-normal-completion-with-an-ai-fifo)

| Controllers | AI | MI.SI | MI.SP | MI.SP minus MI.SI | DMEM bytes at MI.SI |
| --- | --- | ---: | ---: | ---: | ---: |
| Four | idle | 57,026–57,227 | 73,491–73,925 | +16,362 to +16,758 | 381,440–382,616 |
| Four | FIFO | 57,012–57,124 | 73,709–73,824 | +16,618 to +16,812 | 380,320–380,928 |
| None | idle | 48,013–48,134 | 73,783–74,190 | +25,649 to +26,131 | 304,256–305,200 |
| None | FIFO | 47,975–48,119 | 73,973–74,069 | +25,877 to +26,090 | 303,232–304,000 |

| Controllers | AI | Bytes at +16,384 | Bytes at +32,768 | Bytes at +45,056 |
| --- | --- | ---: | ---: | ---: |
| Four | idle | 35,904–36,160 | 175,152–176,048 | 280,160–280,544 |
| Four | FIFO | 35,776 | 174,896–175,280 | 279,552–279,680 |
| None | idle | 35,904–36,160 | 175,152–176,048 | 280,160–280,544 |
| None | FIFO | 35,776 | 174,896–175,280 | 279,552–279,680 |

Paired FIFO-minus-idle shifts use the midpoint of each Count
bracket. The SP completion shifts include both signs.

| Controllers | MI.SI Count | MI.SP Count | MI.SP−MI.SI Count | DMEM bytes at MI.SI |
| --- | ---: | ---: | ---: | ---: |
| Four | −155.5 to +38.5 | −154 to +262 | +1.5 to +277 | −2,168 to −512 |
| None | −67 to +0.5 | −132 to +224 | −132.5 to +291 | −1,712 to −560 |

The pinned Mupen64Plus v23 binary set ran the same ROM in the
packet harness with four neutral controllers. Launch AI_LEN was zero
with AI idle and `0x1f8` with the FIFO active. Both AI arms reached
the expected final payload and addresses. MI.SP preceded MI.SI.
The halted SP was already at the second descriptor's terminal cursor
at every fixed checkpoint and MI.SI. The signed deviation columns
subtract the corresponding four-controller hardware brackets.

| AI | Mupen MI.SI | SI deviation | Mupen MI.SP | SP deviation | SP−SI deviation |
| --- | ---: | ---: | ---: | ---: | ---: |
| idle | 57,435–57,523 | +208 to +497 | 2,967–3,136 | −70,958 to −70,355 | −71,297 to −70,700 |
| FIFO | 57,413–57,485 | +289 to +473 | 2,991–3,044 | −70,833 to −70,665 | −71,304 to −70,987 |

Mupen manifest SHA-256 `a92e1843a9af1ded5c3de3e2a88e9b77343243e8000b2d2f361a9c8559400881`.
Guest packet SHA-256 `09b9bff1c163b14edbb7539e89c9478d04fa1d4091818a8a167e296b1b4076be`.
Four-controller raw USB SHA-256 `83d2c7c0d991ecfd91e3a1d0bfdfaec79da2f4d83a17fa514af0101fb5400150`.
No-controller raw USB SHA-256 `5cae6b5367b39661a07df834f7014cf7d903e9bd7747f25acf17fdeca4db1291`.

The stock-game event order motivated this controlled fixture. The
b7-calibrated Mupen replay supplied two 17 ms SI approach holds at
q2619 and q2623. The physical boot and the default Mupen replay used
neither hold. The default replay preserved SP-before-SI ordering with
the same ROM, movie, save, upper buffer, sampled VI position and idle
DPC. All times below are launch-relative CP0 Count.

| Stock-game run | Audio list bytes | Launch AI_LEN | First normal SP | First SI callback | SP at SI callback |
| --- | ---: | ---: | ---: | ---: | --- |
| N64 | `0xA28` | `0x120` | +252,721 | +142,873 | Running, DMA busy |
| Mupen v23 default | `0xA58` | `0x128` | +15,173 | +130,356 | Halted |
| Mupen v23 with progressive DMEM | `0xA58` | `0x128` | +138,365 | +124,252 | Running, DMA busy |
| ares v15 default | `0xA58` | `0x120` | +187,890 | +125,168 | DMA busy |

The progressive-DMEM trial used the same no-hold ROM, movie, save and
StartGo snapshot as sealed Mupen. With the opt-in core change, the RSP's
`RD_LEN=0xFFFFFFFF` was admitted at +14,316 Count from an idle DMA state
as 256 rows of 4 KiB with `0xFF8` source skip. Progressive service was
sufficient to move the normal SP event after the busy SI sample. The
first normal SP was still −114,356 Count relative to N64, and the
launch list size and absolute DMA progress differed.

Default ares used no programmed approach holds or provisional paint
deadline. It reproduced SI-before-SP ordering and the N64 launch AI_LEN
with a different CPU-generated audio list. Ares used the lower buffer
at `0x1D0500`, with its first malformed command at offset `0xD8`. The
N64 used the upper buffer at `0x1D3700` with offset `0x1B8`. Both
observed the operand `0x03103F7D`. Ares issued the 256-row wrapping read
from `0x1D0F58` at +40,850 Count.

The game intervals reflect different input lists and cannot calibrate a
DMA rate. Matching AI_LEN alone leaves the audio task phase open. The
opening retrace differences recur in the title and menu timing work,
where their cause remains open. In both AI arms, test 1024 requires
BUSY and matching source/local progress inside the first RSP-issued
descriptor at MI.SI, followed by a separately acknowledged normal MI.SP
after the short successor drains. Its signed timing ranges come from
the standalone console captures.

Observer receipt SHA-256 values

- N64 `dc87da5d0200160d96420c6533d9beddcacbc3e3d29d007b3f30e312b48bcacd`
- Mupen v23 b7-calibrated `1d46b231ac97abfec56ff1d9643c72a4daf43e3ded3649ab9f3b295ba9eedaad`
- Mupen v23 default `fc0e448236affd03119f2ee633aebd132c69f4b346decf9e3905c9414a15600b`
- Mupen v23 with progressive DMEM `8642663e334d4dd024b531d2e9aa7f671089efb7cfb7ea6c25f33784651e7af8`
- ares v15 default `335920dead3e2c83920239252bb00c2c536c88016c13fb1d9c0c988d09162f6c`
  with build ID `7c46c4f4d7287bce9ec8e1be819fec120ec5a2fcdf08d2b500cc743aa856bae0`

## Reciprocal CPU and wrapping DMEM DMA bandwidth

Tests 1021–1023 were integrated on top of `482ea2a` with the pinned
libdragon SDK. The source archive build used the CRC1 identifier.
ROM SHA-256 `d553e16ebf6f47dec891030bef1523e22523ec48f6ff9f9dc64c7da1d936fd15`.

The NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB after 5.021 seconds off. The
Teensy supplied four neutral controllers. All three new rows,
progressive DMEM and IMEM rows 277–278, and the SI milestone row
1020 passed. Targeted reruns passed all three new rows. The full
batch completed 575 rows with 201 exact matches,
140 timings in range, 231 observations
and one expected breakpoint. The documented X7 format difference
(139) and early controller-fixture timing (539) were the only exceptions.
All three corrected optical packets matched USB.

The four cold-batch and four rerun samples per context share the
same 12,000-Count CPU budget and start at VI halfline 192. The
earlier calibration used the same descriptor and sampler. The
source layout was consolidated before qualification to retain the
older paced-RDP framebuffer addresses. For each DMA window, the
extrema include both endpoint cursor brackets and their sampling
traffic. The delta table uses the midpoint of each paired byte
difference. Tests 1021, 1022 and 1023 use quiet, VI-only and
RDP-only bus conditions respectively.
[Test schedule](rsp.md#reciprocal-cpu-and-wrapping-dmem-dma-bandwidth)

| ID | Parked DMA bytes | Reading DMA bytes | CPU reads with DMA | CPU reads with SP idle |
| ---: | ---: | ---: | ---: | ---: |
| 1021 | 103,912–107,136 | 79,288–80,952 | 322–323 | 542 |
| 1022 | 84,544–86,632 | 60,944–62,056 | 309–312 | 488–489 |
| 1023 | 103,912–106,624 | 79,416–80,952 | 322–323 | 540–541 |

| ID | Loaded minus idle CPU reads | Reading minus parked SP bytes | CPU median | SP median |
| ---: | ---: | ---: | ---: | ---: |
| 1021 | −220 to −219 | −26,248 to −24,112 | −220 | −24,368 |
| 1022 | −180 to −176 | −24,852 to −23,296 | −177.5 | −23,760 |
| 1023 | −219 to −218 | −25,736 to −23,984 | −218.5 | −24,272 |

| ID | Calibration CPU read difference | Calibration SP byte difference |
| ---: | ---: | ---: |
| 1021 | −220 to −218 | −25,672 to −24,560 |
| 1022 | −185 to −176 | −24,884 to −23,296 |
| 1023 | −218 to −217 | −25,736 to −24,560 |

### Emulator comparison

Selected Mupen v23 exposed terminal SP cursors in both DMA arms
on the same ROM. The byte-for-byte rebuild of the published
quiet-bus prototype passed #277 and preserved the selected
results at #278 and #1020. It exposed valid in-flight cursors
in the bandwidth fixture and completed 2,182 CPU reads in both
read arms. Its SP progress barely changed with CPU traffic.
The RDP-only context also exposed a completed FullSync at the
opening edge on both emulator builds.

| ID | Prototype parked DMA bytes | Prototype reading DMA bytes | Prototype SP byte difference |
| ---: | ---: | ---: | ---: |
| 1021 | 103,296–105,960 | 103,552–105,064 | −896 to +552 |
| 1022 | 103,296–104,040 | 103,552–105,192 | +180 to +1,076 |
| 1023 | 103,296–103,936 | 103,552–104,808 | +180 to +744 |

The earlier same-build game comparison observed 966,656 bytes in
the active first descriptor at the prototype's +129,225-Count SI
callback. The N64 observed 662,432 bytes at +154,546. The first
SI issue time and previous DP ordering differed as well. The
synthetic timing bands come from the fixed-Count console trials.

The prior Accu64 and game receipts have SHA-256
`9e7743f25ffd38ee48946efc8b7f3db5a67c36ac33c6a386944f644c4a6cc4c1`
and `a6300eadeb6712f0267a25bb074c3168220274538c35b83f1aa59cd0d40304fc`.
The qualification raw USB SHA-256 is
`8c0b68c04bf540d017cc7edbf7626be5dd1c2b458da30d924ed12dee37b6f2d9`.
The exact-ROM Mupen reference and prototype RAM exports have SHA-256
`340f375b536dc25bc65a6c4607134ff45895f10ca5aaa462196e276d9a245891`
and `0ec6e40fe968dce67f6cfbf990f487f87428d76d8eea9bfbb5843f5251c8fda8`.

## SP DMA progress at SI completion with prior RDP work

Test 1020 was integrated on top of `961dfb7` using the pinned
libdragon SDK. The source archive build used the CRC1 identifier.
ROM SHA-256 `2ca572bf3794ccca66eb118edc6adfff76a9ac7a1bfeffa2b3544cb73c538134`.

The same ROM cold-booted on the NTSC N64 with the Expansion Pak and
EverDrive-64 X7 after 5.024 seconds powered off
with four neutral controllers and 5.026 seconds
with no controllers. Both full batches and targeted reruns passed
1020. The four-pad run completed 572 rows with 198
exact matches, 140 timings in range, 231
observations and the expected breakpoint. The existing X7 boot-format
difference (139) and early controller-fixture timing (539) were its
only exceptions. The no-pad run had all 141 timings in range.
Each boot’s three corrected optical packets matched USB.

Each arm has six measurements per controller fixture, three during
the cold batch and three in its targeted rerun. Event brackets are
relative to SP release and include MI polling traffic. The RSP startup
loop gives the old list time to finish while the ordinary SI transaction
is underway. Both arms saw active first-descriptor progress at MI.SI
and a later BREAK at the terminal second-descriptor cursor. The raw
running SP PC varied on hardware. The halted BREAK PC, DMEM payload,
RDP payload and controller guards agreed.
[Test schedule](si.md#sp-dma-progress-at-si-completion-with-prior-rdp-work)

| Controllers | Prior list | SI trigger | MI.DP | MI.SI | SP BREAK | First SP payload bytes at MI.SI |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Four neutral pads | Drained | 1,027–1,098 | — | 57,041–57,160 | 74,762–75,062 | 382,744–383,384 |
| Four neutral pads | Outstanding | 1,029–1,038 | 2,683–2,760 | 57,031–57,124 | 74,787–74,871 | 382,616–383,128 |
| No pads | Drained | 1,027–1,098 | — | 48,014–48,116 | 75,043–75,345 | 305,456–305,968 |
| No pads | Outstanding | 1,028–1,038 | 2,682–2,760 | 47,976–48,135 | 75,048–75,120 | 305,200–306,096 |

| Controllers | Outstanding minus drained SI latency, Count | Outstanding minus drained first SP payload, bytes |
| --- | ---: | ---: |
| Four neutral pads | −55.5 to +44.5 | −768 to +384 |
| No pads | −43.5 to +82.5 | −640 to +640 |

Selected Mupen v23 ran the same synthetic ROM with four full-width
neutral replies and passed the controller and payload controls.
In the outstanding arm DPC was already at terminal CURRENT with
STATUS `0x80` and MI.DP set at launch. It observed BREAK at
2,980–3,256 Count and SI at 57,428–57,544 Count.
Its SI snapshot had SP_STATUS `0x43` and SP_DRAM_ADDR
`0x245fe0`, the terminal second-descriptor address.

The separate game observer paired the exact diagnostic ROM
`7c7521c3feb32afb22f064eebc0896159bf3b1cc0777aae9cbdfe5acb8b55e96`.
On N64, old DP was delivered at +14,970 Count, SI at +154,546
with the first SP transfer in progress at `0x316780` and PC
`0x484`, and an
unregistered SP BREAK at +255,655. The v23 replay began with
DPC already drained and saw the second transfer's terminal address
`0x5355a0` and PC `0x334` at its earlier SI callback (+129,225).
Both endpoints
were poll 3906 on all four controllers. The stock BREAK instruction
and the sources of its device timing divergence remain open.
Receipt SHA-256 values are
`52b616a0008e904cbd3cf6c8b02db124b6996f9642e02e64f9c23dd402ed7e43`
(N64) and `5c110d521dd3989e668604e18d753ecb07fe2716cc2806032e94f8673468a09a`
(Mupen v23).

The four-pad and no-pad USB wire captures have SHA-256
`a1c47897c04c50c41788585a2e54323547701034d8ee9d6aa1ade42ac15807f6` and
`34080652f9c04501b48eea0acfa1ec9e28fe582aca725285ff88fe8da3e555f9`.
The v23 RAM export has SHA-256 `5d9ae04955cac637c7afb714ab1c96ce05cdc8e6b91c296a419b77276617760a`.

## Repeated dependent D-cache conflicts

Tests 1010–1017 were integrated on top of `7cd2d39` with the
[pinned libdragon SDK](development.md#build-locally). The source archive build used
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
[Test schedule](memory.md#repeated-dependent-d-cache-conflicts)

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

## VI scanout and paced RDP FullSync

Tests 378–379 were integrated on top of `900affc` using the
[pinned libdragon SDK](development.md#build-locally). ROM SHA-256
`34ff1928b32abb0d33d13a8c50cf14c4004f8f5f54cc57227286d147a7625d7c`.

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted
the ROM from volatile USB with all four controller ports supplied
by the neutral Teensy fixture. The qualifying boot followed 5.025 seconds powered
off. The full batch completed 563 rows with
197 exact matches, 132 timings in range,
231 observations and one expected breakpoint.
The documented X7 boot-format difference (139) and early controller
fixture timing (539) were the only exceptions. An earlier
link layout produced a repeatable cold-batch outlier at LW timing
ID 789. The isolated fixture layout passed ID 789 in the cold
batch and targeted rerun without changing its timing band. The pacing rows
apply their reference bands before display initialization. Later USB
reruns preserve all raw timing and register samples as observations.

Each arm used the same 16-bit VI mode, the same eight fill rectangles
and the same four CPU END offers. The blank arm set H_START to zero.
Each arm allowed a full field for VI to settle. Separate warmup draws
in both modes removed a fast first blank draw from the scored windows.
The qualifying USB reruns retained the cold-start contrast. An earlier
boot produced near-zero contrasts in its post-display reruns.
[Test schedule](rdp.md#vi-scanout-and-paced-fullsync)

| Launch halfline | N64 H_START=0 latency | N64 visible latency | N64 paired contrast | Calibration paired contrast | N64 median | Mupen v23 median | v23 minus N64 median |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 192 | 319,389–319,492 | 307,555–307,784 | −11,857 to −11,676 | −11,917 to −11,616 | −11,721 | +0 | +11,721 |
| 416 | 302,206–302,683 | 293,885–294,046 | −8,797 to −8,163 | −8,662 to −8,160 | −8,335.25 | −0.25 | +8,335 |

The bounds include uncertainty from bracketing the final END write
and the first MI.DP assertion. DPC_CURRENT was 56 bytes short of the
terminal address at the pre-END sample. After the write, END showed
the terminal address while CURRENT was either 56 bytes short or
already at END. At MI.DP, END
and CURRENT both reached the terminal address, STATUS was `0x80`,
and both framebuffer corner words had changed to their final color.
ACK cleared MI.DP. The conservative paired final-END skew bounds over both phases were −7 to +8 Count.

Selected Mupen v23 ran the same ROM. Its contrast medians were +0 and -0.25 Count at 192 and 416, and both medians exceeded the N64 bounds. MI.DP was visible
by the first poll after the final END snapshot. The terminal cursor, framebuffer and ACK controls passed.

The distinct parked-list comparison on N64 used 731 paced END offers
and measured a positive visible-minus-blank contrast of 55,248–55,529
Count at halfline 192 and 54,570–54,854 at halfline 416. The parked
RSP and same-visible AI-only controls are retained with the receipts.
The sealed ares and Mupen receipts for that list showed zero contrast.
The live observer saw prior graphics busy at the next audio launch
and dispatched DP before the first SI callback. The historical
software worker had already finished the same list by that launch.
These timings describe distinct schedules and workloads.

The N64 parked-list comparison receipt hashes are
`f8f6ca9387162a0ec151e929d4d0ea2c13c74eb4bd51075d40857ea64a1841ba`
(halfline 192) and
`9150c2078479add7554656f46e63aa98334a9e9f0d1b59de349ec892c9e0a1f8`
(halfline 416). The phase-192 software receipt hashes are
`92277f3f16268ba31badb7359f9efb50c85bdfa23c90077f3cee04ed5764c8b5`
(ares) and
`c8a28268a5f1fc6e54f9f196d3d168dafb50c135e11989c6bd79be16f00e4d27`
(Mupen).

USB round trips for IDs 24, 524, 378, 379 and 789 completed.
All three corrected optical packets matched their USB generations.
Qualification wire SHA-256
`8acbbcd7d739d91a05b801e14d4f3be0bbc2d3dfb8c1180746d2feb3a874dae4`.
The locked v23 RAM export SHA-256 was
`cd5b29cd486f67cb43aaeb93f1a79be219a29558d2dfeca7fd5a39059feb865e`.
The calibration ROM retained in the same run archive has SHA-256
`ac17f11570c9f93fa080aede89079fd54823a87039b1b25577ef03fa1ce85366`.
The calibration used the same relocated buffers and timing sequence.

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

## Uncached loads at fixed VI lines

Tests 854–857 were integrated on top of `fa991ed` using the
[pinned libdragon SDK](development.md#build-locally). Qualification ROM SHA-256
`4fdf7e7544ee3b4b41aceabd8e26b09f1418ea242fbdc36828288a3c5099d725`.

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted
from volatile USB after 5.021 seconds powered off. The Teensy supplied
neutral input on all four ports. The suite completed 561 rows with
197 exact matches, 130 timings in range, 231 observations and one
expected breakpoint. The two documented exceptions were the X7
VI-format difference at ID 139 and the early port 2 fixture timing at
ID 539.

Each of the two cold boots included 16 trials at each halfline, split
between the full batch and individual test reruns. Both ROMs used
byte-identical timed instructions. Every window began and ended at the
expected beam positions, with DMA active at both edges. Checks for
the load checksum, RSP store, final IMEM payload, final cursors and
drain all passed. The timed loop ran for 12,003–12,028 Count at halfline
142 and 12,002–12,027 Count at halfline 522 on the qualification boot.
The DMA byte figures span the guest's two cursor reads.
[Test schedule](rsp.md#uncached-cpu-loads-at-a-fixed-vi-line-during-imem-dma)

| VI bracket | Measure | N64 calibration range | N64 qualification range | N64 qualification median | Mupen v23 range | v23 median minus N64 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 142→150 | CPU loads | 357–360 | 357–360 | 359 | 2,182 | +1,823 |
| 522→4 | CPU loads | 390–391 | 390–391 | 391 | 2,182 | +1,791 |
| 142→150 | DMA bytes | 38,984–39,880 | 38,984–40,264 | 39,304 | 96,824–97,720 | +57,776 |
| 522→4 | DMA bytes | 49,888–50,656 | 49,760–50,912 | 50,016 | 96,824–97,592 | +46,936 |

Selected Mupen v23 ran the qualification ROM and matched both beam
brackets and the functional controls. It exceeded all four timing bounds.
Its DMA values are the model's reported cursor advances.

The independent standalone cartridge, SHA-256
`62badab857ceccdf154231a959a009f60ac61709984198fea19caa8f5ec91a98`,
measured 301–303, 312–314 and 323 CPU loads on N64 at VI start lines
142, 508 and 522. Its DMA results were 63,608–63,864, 70,280 and 77,712
bytes. On the same cartridge, selected Mupen v23 matched the beam
brackets and reported 2,400 loads and 96,184 projected DMA bytes
at all three lines. The N64 and native packet SHA-256 values were
`a5a0fb989507a8f2800e788b1a3bc31f89b726c7aed527a9e72a1d4a9d2ad578`
and `46896d34944430804905baf8bb51d692f6669c84e9b76f8ce8eed998d5dd5394`.
Its loop and cursor sampling schedule differ from the integrated
test, which uses its own calibrated ranges.

The cold USB report transferred 60,034 text bytes in 0.304 seconds.
USB round trips for IDs 24, 524 and 854–857 completed on both boots.
All three corrected 640×480 optical packets from the qualification
boot matched their USB generations. Qualification USB wire SHA-256
`28159d0fa0f27d14ed0cc69ae0245968940369660d256a6335310361e98d9be8`.
Mupen v23 Accu64 RAM export SHA-256
`450d34d9d0dcc371984b93f60d203aac2501b1950d5762a9bc94ff480ced80a1`.

## D-cache index writeback and invalidate

Tests 32–35 were integrated on top of `13d5e94` using the
[pinned libdragon SDK](development.md#build-locally).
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
[Test schedule](cpu.md#d-cache-index-writeback-and-invalidate-timing)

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

### Data Matrix photo mode

Photo mode was integrated on top of `b2da612` using the
[pinned libdragon SDK](development.md#build-locally), with full startup batches and no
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

#### Controls and screenshots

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

#### Retained evidence

[Provenance and decoded packets](photo-mode-validation.json) record the ROM
and screenshot hashes, source and SDK revisions, batch counts, fixture
exceptions, USB round trips and the durable archive location. The archive
under `~/Library/Developer/Accu64Validation/runs/92309c083472bb32adbe17f2a3cc1686b607e245f34b64fc4940174a2d1ba6e7/`
contains the ROM, ELF, raw USB text and wire stream, original and corrected
captures, controller movies, capture runner and verifier.

All 16 host tests pass, including independent C-encoder/ZXing round trips,
synthetic rotation, perspective, blur, localized damage and CRC rejection.
This qualification covers console video capture frames; camera photographs
of physical displays and emulator comparisons were not qualified here.

### CPU timing during RSP execution and DMA

Tests 298 and 299 were integrated on top of `ec17341` using the
[pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `def936ae985aa593fda4797818081ec1fdf0c2d3da7e6e16d73b0c59732e3f18`.

#### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted
the same ROM twice from volatile USB after power-off intervals of
5.030 and 5.026 seconds. The Teensy supplied neutral
input on all four ports. Both full batches completed 553 rows.
The first recorded 197 exact matches, 122 timings in range,
231 observations, and the expected breakpoint. The X7 boot
difference (139) and fast port 2 INFO fixture timing (539) were the
only exceptions.

A preliminary optical run caught SI test 546 sampling SI_STATUS
`0x0309` just before MI_INTR first read `0x02`. The reads straddled
completion. The guest now preserves both reads and checks settled
SI status and pending bits after drain and before ACK. The updated
test passed the cold and targeted runs here.

The two CPU workloads passed at boot and on targeted USB reruns.
Both DMA arms stayed busy at the samples on either side of the CPU
window, and their RDRAM cursors advanced. The resident RSP was
running with stationary cursors. The table includes 16 samples per
arm across two cold boots and one targeted USB rerun after each
boot. Each signed pair subtracts the idle Count of the same
repetition. The ranges of cohort medians retain half ticks. Cursor
advance is the change in SP_DRAM_ADDR, including row skips.
[Test schedule](rsp.md#cpu-timing-with-a-resident-rsp-or-sp-dma)

| Workload | Arm | CPU Count | Paired Count | Paired median | Cursor advance (bytes) |
| --- | --- | ---: | ---: | ---: | ---: |
| Compute | idle | 4,610 to 4,611 | 0 | 0 | — |
| Compute | resident RSP | 4,610 to 4,611 | -1 to +1 | 0 to +0.5 | — |
| Compute | read DMA | 4,610 to 4,611 | -1 to +1 | 0 to +0.5 | 81,664 to 82,176 |
| Compute | write DMA | 4,610 to 4,611 | -1 to +1 | 0 to +1 | 88,064 to 88,832 |
| Cached mix | idle | 5,122 to 5,123 | 0 | 0 | — |
| Cached mix | resident RSP | 5,122 to 5,123 | -1 to +1 | 0 | — |
| Cached mix | read DMA | 5,122 to 5,123 | -1 to +1 | 0 to +0.5 | 90,368 to 91,136 |
| Cached mix | write DMA | 5,122 to 5,123 | -1 to +1 | -0.5 to 0 | 97,024 to 98,432 |

#### Emulator comparison

Sealed Mupen v23 ran the same ROM and preserved the idle and resident
controls. Both DMA arms completed before the timing window, and each
row flagged the missing BUSY and cursor witnesses. The signed midpoint
difference below subtracts the matching N64 Count range midpoint
from that of v23. The mixed cached workload also ran slower with the
SP idle.

| Workload | Valid arm | v23 CPU Count | Signed midpoint difference | v23 paired median |
| --- | --- | ---: | ---: | ---: |
| Compute | idle | 4,610 to 4,611 | 0 | 0 |
| Compute | resident RSP | 4,610 to 4,611 | 0 | 0 |
| Cached mix | idle | 5,634 to 5,635 | +512 | 0 |
| Cached mix | resident RSP | 5,634 | +511.5 | -1 |

#### USB and optical verification

The first cold report sent 50,876 bytes in 0.248 seconds.
USB round trips for IDs 24, 524, 298, 299, and 546 completed on
both boots. Raw SP witnesses and paired timings were checked
against the result rows. The three corrected 640×480 optical
packets matched the corresponding USB reports.

#### SI destination visibility

Tests 545 and 546 were integrated on top of `5eec26e` using the
[pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `f21b3d7385a61df0edb3b62f0a5e627f04fdab87a71db62355101a4e216c08a7`.

##### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted the
same ROM from volatile USB with the neutral four-pad fixture and
with all controller ports disconnected by the fixture. The
power-off intervals were 5.030 and 5.024 seconds.
Both SI rows passed at boot and on targeted USB reruns in each
configuration. The four-pad full batch completed 551 rows with
195 exact matches, 122 timings in range, 231 observations,
and the expected breakpoint. The documented X7 boot difference
occurred at ID 139. The port 2 INFO fixture was early at ID 539.

The uncached word was `0x8ba7dce1` on both sides of the trigger.
The first changed word was `0x00ffffff` with no wire request,
`0xff010401` with P1 present, and `0xff018401` with P1 absent.
All three changes were observed at SI_STATUS `0x159` with MI.SI clear.
The IRQ sample read SI_STATUS `0x1008` and MI.SI set. After ACK,
the word held and both pending flags cleared. All values include the
inherited sticky error bit. The cached first response word remained
`0x313a434c` in both P1 transactions. Invalidation exposed the neutral
response on the connected fixture. [Test schedule](si.md#si-read-destination-visibility)

##### Count brackets

The brackets include the guest's sampling traffic and use the Count
read immediately before the trigger as zero. The N64 ranges combine
cold and targeted samples. The first changed word preceded MI.SI by
the following bounded intervals in Count: no-wire 1,256–1,439, P1 present 1,281–1,400, P1 absent 1,284–1,428.

The signed midpoint difference is Mupen minus the N64 range
midpoint. The signed gap is the nearest-edge deviation for disjoint
brackets, or zero for overlapping brackets.

| Transaction | Event | N64 Count | Sealed v22 Count | Midpoint difference | Signed gap |
| --- | --- | ---: | ---: | ---: | ---: |
| no-wire | change | 29,644–29,820 | 29,681–29,696 | -43.5 | +0 |
| no-wire | MI.SI | 31,023–31,160 | 29,684–29,699 | -1,400 | -1,324 |
| P1 present | change | 41,925–42,113 | 42,356–42,371 | +344.5 | +243 |
| P1 present | MI.SI | 43,269–43,450 | 42,359–42,374 | -993 | -895 |
| P1 absent | change | 39,678–39,881 | — | — | — |
| P1 absent | MI.SI | 41,026–41,246 | — | — | — |

Sealed Mupen v22 used the same ROM and returned the same neutral P1
response in this comparison. It also retained the immediate sentinel.
Its first changed sample already had MI.SI set and SI idle in both
arms. On the connected transaction its KSEG0 alias had changed by
ACK. Its completed write cursor stayed at the starting address, while
the N64 advanced it by 56 bytes.

##### Mupen v23 cache-storage candidate

The candidate ran the same Accu64 ROM and neutral fixture as v22.
Its connected P1 arm retained the cached command response word
`0x313a434c` through ACK and returned `0x00000000` after
invalidation. The sentinel and both visibility and MI.SI brackets
matched v22 exactly in both arms. The first changed sample still
had MI.SI set and SI idle, and the write DMA cursor still failed
to advance. Both rows returned `0x00002002` for those two checks.

The independent stock-game replay restored the physical backing-word
witness with unchanged trigger and callback times.
[Paired replay provenance](si.md#si-read-destination-visibility)

##### USB and optical verification

The four-pad cold report sent 46,978 bytes in 0.228 seconds.
USB round trips for IDs 24, 524, 545, and 546 completed with both
fixtures. Both raw USB reports passed verification. The four-pad
run's three corrected 640×480 optical packets matched its USB
reports. The no-controller capture produced blank video frames.

##### DP FullSync and SP interrupt delivery

The three controls were integrated on top of `c3c4ace` using the
[pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `67cd829d3437600109536a37a8ce39011e02694f3aed51853f06482d67337ea9`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 cold-booted the
same ROM twice from volatile USB, after power-off intervals of
5.028 and 5.023 seconds. The neutral Teensy replay
used all four controller ports. Both full batches completed 549 rows
with 193 exact matches, 122 timings in range, 231 observations, and the
expected breakpoint. The documented X7 boot difference (139) and fast
port 2 INFO fixture timing (539) were the only exceptions.

Both SP assertions ran during DMA in all three arms. In the early
FullSync arm, the first SP ACK left MI.DP pending (MI moved from
`0x21` to `0x20`) with SP_STATUS `0x284`. In the late arm, SP2
was already pending at SP_STATUS `0x305` when the CPU initiated
FullSync, and both sources were pending at `0x301` after DMA drain.

Both co-pending windows dispatched SP then DP through the SDK.
Before the window MI was `0x21`, in the SP callback it was `0x20`,
and in the DP callback it was `0x00`. The no-DP arm dispatched
only the two SP callbacks over its two windows. Its second
SP_STATUS was `0x305`, the same as in the early arm.
[Test schedule](rsp.md#dp-fullsync-with-two-sp-interrupts)

The brackets below are Count relative to RSP launch. Each range
covers two cold boots and one targeted USB rerun per arm after
each boot. The first-source sample occurs before releasing the
SIG0 gate in the early arm and after SP2 in the other two arms.
The late arm took 5,726–6,481 Count between the SP2 staging
and joint-pending samples. These brackets measure the guest's own
sampling and dispatch schedule.

| ID | SP1 callback | First-source sample | Before second dispatch | SP2 callback | DP callback |
| --- | ---: | ---: | ---: | ---: | ---: |
| 295 | 2,513–2,620 | 3,216–3,493 | 3,345–3,635 | 3,537–3,956 | — |
| 296 | 1,694–2,458 | 1,928–3,016 | 2,067–3,143 | 2,304–3,444 | 2,559–3,729 |
| 297 | 1,744–2,458 | 1,981–2,985 | 8,443–8,803 | 8,621–9,024 | 8,780–9,204 |

###### Emulator comparison

Sealed Mupen v22 ran the same ROM. Its MI bits and callback order
matched all three arms. DMA BUSY was clear at every staging and
callback sample, so each row differed in its DMA status checks.

###### USB and optical verification

The first cold report sent 45,581 bytes in 0.217 seconds.
USB round trips for IDs 24, 524, and 295–297 completed on both
boots. All raw bracket and callback fields and the three corrected
640×480 optical packets were checked against the USB reports.

###### Integrated memory and contention suite

The 546-row suite integrates the memory/combined-contention probes and fast
mode on top of `0fba356`, including the newer CPU, RSP and controller timing
checks. It uses the [pinned libdragon SDK](development.md#build-locally). The full ROM has
SHA-256 `902b1b8daff58f32a46193c0abd6fbef5a98c298f136e2f8375ba16833dc9933`;
the fast-start ROM (`ACCU64_FAST=1`) has SHA-256
`0a7246a01a71af49040c20062a8fbf6010dc0bdc14dc2bafd821268c38772126`.
Both were cold-booted from volatile USB on the NTSC N64 with Expansion Pak,
EverDrive-64 X7 and neutral Teensy replay on all four controller ports.

| Result | Full cold boot | Fast-start cold boot |
|---|---:|---:|
| Exact matches | 190 | 190 |
| Known boot difference, ID 139 | 1 | 1 |
| Timings in range | 122 | 122 |
| Known replay-board INFO timing outside range, ID 539 | 1 | 1 |
| Recorded observations | 231 | 215 |
| Intentional fast skips | 0 | 16 |
| Unintentionally missing observations | 0 | 0 |
| Expected faults | 1 | 1 |
| Other faults or pending rows | 0 | 0 |

The known boot difference remains `VI_CONTROL = 0x00013002`. ID 539
reproduces the replay board's early port-2 INFO response documented in the
controller qualification below. Its reference was preserved. Runtime
batches also encountered the existing PI 600 entry-state guard (skip reason
1); the cold batches did not. All memory/contention witnesses and retained
audio checks passed. No timing expectations were relaxed for this landing.

###### Modes and phase controls

USB `FAST` completed in **18.035 seconds** and `ALL` in **43.423 seconds**,
including their reports. Fast mode omits only audio observations 412–415
and dense combined PI/SI cohorts 824–835 with reason `0x00020000`.
All other memory probes, core gameplay combinations and both
refresh-anchored profiles remain enabled. The fast-start cold boot checks
the build option independently of the runtime command. `RUN 412` completed
in 2.315 seconds; `ALL` restored all 16 excluded rows.

Fresh `RUN 836` and `RUN 842` cohorts completed in 2.388 and 2.395 seconds.
The cold refresh-anchored VI/RDP/AI and VI/RDP/AI/SP profiles reported maximum
edge brackets of 35 Count each (about 0.75 microseconds). Their
starting-phase envelopes were 190–320 and 203–342 Count after the observed
marker. These are measured polling bounds, not electrical bus timestamps.
`RUN 900` also verified the relocated memory ID. The provisional `mem.*`
range 700–798 is now 900–998 to preserve main's existing COP1/refill IDs;
older transcripts retain their original IDs and ROM identities.

###### Evidence and checks

[Reference rows](landing-reference.txt) preserve recovery, audio and all
153 memory/contention rows from the full cold, runtime-fast and runtime-full
batches. [Provenance](landing-reference.json) records both ROM hashes,
source revision, full transcript/wire hashes, counts, expected exceptions,
command timings, optical packets and durable archive locations. The raw
captures and pinned ROMs are retained under the runbook's
`~/Library/Developer/Accu64Validation/runs/<ROM SHA-256>/` directory.
Earlier memory measurements remain in the separate
[pre-integration qualification](memory-qualification.md).

The full cold report transferred 43,872 text bytes in 0.215 seconds; launch
to its first report took 44.303 seconds. CPU 24 and SI 524 USB round trips
completed on both builds. The three README screenshots show the full cold
summary, first result page and CPU 24 timing detail. The fast summary below
shows 215 observations, 16 skips and zero missing observations. Corrected
640×480 images were visually inspected, CRC-decoded and checked against
the corresponding USB generations.

Every commit boundary built successfully and passed its host tests.
Both final build modes reproduce their qualified ROM hashes. All 12 host
tests and the extracted-reference validation pass.

![Integrated fast-start summary](screenshots/console-fast-integrated.png)

###### Earlier SP interrupt and DMA qualification

The SP interrupt and DMA controls were integrated on top of
`7b65c3d` and built with the [pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `5c8f62e173b961a869f10ce7d4e14cf1d52e8ec4b3b5625eb766f6b4e3677ee9`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.023-second power-off interval.
The Teensy fixture supplied neutral replay on all four ports. All
393 rows completed with 190 exact matches, 122 timings in range, one
timing outside its range, 78 observations, and the expected breakpoint.
The documented X7 boot difference occurred at ID 139. The INFO check
at ID 539 again flagged the known fast port 2 fixture timing
(77,414 Count).

The first combined build exposed cold instruction fetches during
the existing COP1 D-cache timing windows. Prefilling the instruction
lines before data-cache preparation removed that layout dependency.
With prefill, the cold LWC1 row (ID 704) returned doubled medians of
4,818 and 4,819 across the two qualification builds. The lower bound
moved from 4,820 to 4,818 in doubled units. All other bounds are as
previously qualified.

IDs 292–294 passed at boot and on targeted USB reruns. The two
assertion arms returned MI.SP 1, 0, 1, 0 across the two ACKs.
The single-assertion control returned 1, 0, 0, 0 with the same
SP_STATUS values. The first ACK bracket read `0x284` throughout.
The second read `0x305`. Both had DMA BUSY set and BROKE clear.
The drained status was `0x301`.

The following Count brackets give the observed envelope across boot
and targeted runs, relative to the synthetic DMA launcher. They are
diagnostics for this guest schedule. [Test schedule](rsp.md#sp-interrupts-during-rsp-dma)

| ID | Before ACK 1 | After ACK 1 | Before ACK 2 | After ACK 2 | Drained |
| --- | ---: | ---: | ---: | ---: | ---: |
| 292 | 229–313 | 411–495 | 615–696 | 833–874 | 8,308–8,392 |
| 293 | 549–568 | 613–697 | 715–853 | 785–1,037 | 8,026–8,244 |
| 294 | 549–568 | 612–697 | 711–867 | 771–1,047 | 8,023–8,209 |

###### Emulator comparison

Sealed Mupen v22 ran the same ROM. Both MI.SP assertions and both ACK
clears matched in the two-assertion arms. The single-assertion control
also matched its MI.SP sequence. DMA BUSY was clear at all ACK
samples, setting failure bit 8 in each row.

###### USB and optical verification

The cold report sent 32,644 bytes in 0.159 seconds.
Reruns of IDs 24, 524, and 292–294 returned complete batches. ID 24
measured 130 Count within its 129–130 range, and ID 524 recorded all four
controllers. The three corrected 640×480 screenshots matched their
corresponding USB reports.

###### Earlier qualification

Controller timing checks were integrated on top of `30b1481` and built
with the [pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `539706d2ea79629b342b770bcd0e03763fe915a40054be7047aa3d49328eab77`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.023-second power-off interval.
The standard capture used neutral Teensy replay on all four ports. All
390 rows completed with 187 exact matches, 122 timings in range, one
timing outside its range, 78 observations, and the expected breakpoint.
ID 139 recorded the usual EverDrive `VI_CONTROL = 0x00013002` difference.

The four-port INFO check (ID 539) caught the known fast port 2 timing
from the replay board. Its early brackets spanned 77,396–77,427
Count ticks, below the 77,570–77,826 reference. The same test recorded
an in-range bracket of 77,636–77,655 ticks. A separate cold boot with
only port 1 active passed all 123 timing checks, including all 15
controller timing rows. That control used the preceding integrated ROM
with SHA-256 `ec07b69004d9a39953355eec7dc0081043f6c69b19877680860df824fc9e18a4`.
[Controller timing bounds and fixture](si.md#controller-detection-and-pif-replies)

The DIV.S issue checks (IDs 769 and 778) matched their existing
references after moving warmup into the assembly probe. The combined
ROM had exposed an instruction-cache conflict between the probe and
the caller used between warmup and measurement.

###### USB and optical verification

The cold four-port report sent 31,409 bytes in 0.158 seconds. USB reruns
of IDs 24 and 524 returned complete batches. ID 24 measured 129 Count
within its 129–130 range, and ID 524 recorded all four controllers.
All three corrected 640×480 screenshots decoded and matched their
corresponding USB batches.

###### Earlier D-cache qualification

The D-cache tag and eviction controls were integrated on top of
`f6d687b` and built with the [pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `668addfc1eb7fd77c457a0feb28a8b653cdcf8cda510c3e5450052d4f035a273`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.022-second power-off interval. The controller
fixture supplied neutral input on ports 1 through 4. The cold batch
completed all 375 rows with 187 exact matches, 108 timings in range,
78 recorded observations, and the expected breakpoint. ID 139 recorded
the usual EverDrive `VI_CONTROL = 0x00013002` difference.

IDs 289–291 passed at boot and on targeted USB reruns. TagLo was
`0x00010cc0` after the fresh fill, after the cached store, and after
Hit Writeback D. The post-writeback DMA returned `0x71946a1d`.
An uncached store then set backing RAM to `0x821b92f0`, and the
cached line still read `0x71946a1d`. The same-index replacement
preserved `0x821b92f0`. The control omitted Hit Writeback D and
eviction wrote `0x71946a1d` over the external word.
[Test schedule and standalone packet](rsp.md#d-cache-hit-writeback-tag)

###### Emulator comparison

Sealed Mupen v22 ran the same ROM. All three TagLo reads were zero.
Both conflict arms read the external store through KSEG0 and left it
in backing RAM after the replacement. The control therefore lacked
the dirty eviction writeback observed on N64.

###### USB and optical verification

The cold report sent 27,385 bytes in 0.144 seconds.
Reruns of IDs 24, 524, and 289–291 returned complete batches. ID 24
measured 130 Count in its 129–130 range. ID 524 recorded all four
controllers. The three corrected 640×480 screenshots were checked
against the corresponding USB reports.

###### Earlier qualification

The D-cache Hit Writeback tag control was integrated on top of
`581acfe` and built with the [pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `f8fed4fa1e23ef15d66f6a04d6575514c3ffa7317c386c2cd162911ab5435b22`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.029-second power-off interval. The controller
fixture supplied neutral input on ports 1 through 4. The cold batch
completed all 373 rows with 185 exact matches, 108 timings in range,
78 recorded observations, and the expected breakpoint. ID 139 recorded
the usual EverDrive `VI_CONTROL = 0x00013002` difference.

ID 289 passed at boot and on its targeted USB rerun. Both backing
reads and the RSP DMA independently returned `0x719435b2` before
Hit Writeback D and `0x71946a1d` afterward. The cached read returned
`0x71946a1d` in both phases. TagLo, read after each DMA, was
`0x00010cc0` in both phases.
[Test schedule and standalone packet](rsp.md#d-cache-hit-writeback-tag)

###### Emulator comparison

Sealed Mupen v22 ran the same ROM. It read TagLo as zero in both
phases and returned the new word in both backing reads and DMA
payloads before writeback. The provisional cache model in the
standalone comparison reported the physical tag with clean-state
bits after writeback.

###### USB and optical verification

The cold report sent 26,827 bytes in 0.129 seconds. Reruns of IDs 24,
524, and 289 returned complete batches. ID 24 measured
129 Count in its 129–130 range. ID 524 recorded all four
controllers. The three corrected 640×480 screenshots were checked
against the corresponding USB reports.

###### Earlier qualification

The RSP-issued IMEM DMA alignment tests were integrated on top of
`9143aa8` and built with the [pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `174758dff5a5ec8da07126f957f7075776b607fc8cabff6f474f161a1edbfea0`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.025-second power-off interval. The controller
fixture supplied neutral input on ports 1 through 4. The cold batch
completed all 372 rows with 184 exact matches, 108 timings in range,
78 recorded observations, and the expected breakpoint. ID 139 recorded
the usual EverDrive `VI_CONTROL = 0x00013002` difference.

All four alignment arms matched at boot and on targeted USB reruns.
The payload at IMEM `0x13f0–0x13ff`, the eight guard bytes on either
side, both aligned terminal cursors and drain status matched in
each arm. [Test schedule and controls](rsp.md#imem-dma-address-alignment)

###### Emulator comparison

Sealed Mupen v22 ran the same ROM and passed all four alignment arms.
The game trace that motivated the test used a provisional cooperative
Mupen path.

###### USB and optical verification

The cold report sent 26,449 bytes in 0.136 seconds. Reruns of IDs 24,
524, and 285–288 returned complete batches. ID 24 measured
130 Count in its 129–130 range. ID 524 recorded all four
controllers. The three corrected 640×480 screenshots were checked
against the corresponding USB reports.

###### Earlier qualification

The bracketed CPU cache and RSP DMA tests were integrated on top of
`c84113b` and built with the [pinned libdragon SDK](development.md#build-locally).
ROM SHA-256 `7f7f53b0eefcfc8398dc42a35da5b76ce19e7d99f1334d7856c16bc957ed8b76`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.025-second power-off interval. The controller
fixture supplied neutral input on ports 1 through 4. The cold batch
completed all 368 rows with 180 exact matches, 108 timings in range,
78 recorded observations, and the expected breakpoint. ID 139 recorded
the usual EverDrive `VI_CONTROL = 0x00013002` difference.

Tests 279–281 matched at boot and on their targeted USB reruns.
Before target writeback, the cached-store arm read
`719435b2 / 71946a1d / 719435b2` in KSEG1, KSEG0, KSEG1 order and
copied `719435b2` to DMEM. After writeback, all four reads returned
`71946a1d`. The uncached-store and neighboring-line controls also
matched their exact expectations. [Test schedule and controls](rsp.md#cpu-to-rsp-cache-publication)

###### Emulator comparison

Sealed Mupen v22 ran the same Accu64 ROM. It read `71946a1d` from
both KSEG1 reads, KSEG0 and the RSP DMA before and after writeback in
all three arms. Both backing readbacks and the actual DMA therefore
showed premature visibility in the cached-store arm.

The stock-game ROM SHA-256 was
`9bf6acefd2f1b7d5800801aefc083f07d70f5d996bf8ed5ecafb4ae08d25d20f`.
Both captures used movie SHA-256
`fe3d987e30aba49bd92f33962f2cde8955eb595b915cc8995b9dc3d0dd4153da`.
The N64's post-controller bracket returned
`400c400c / 400c0000 / 400c400c` with SP DMA busy. Mupen v22
returned `400c0000` for all three reads. The two receipt SHA-256
values were
`a09d1b465ea2ec81b3febf8a6e70de1be1145066f611a8e6cdde125e94e46ea8`
and `045fd31f9d708196105dac33d22c304f721fb4f1021ff2ca823133a951b2787c`,
respectively. The game sample establishes CPU cache and backing RAM
visibility at that point. The synthetic DMA is a separate measurement.

###### USB and optical verification

The cold report sent 26,183 bytes in 0.133 seconds. Reruns of IDs 24,
524, 279, 280, and 281 returned complete batches. ID 24 measured
130 Count in its 129–130 range. ID 524 recorded all four
controllers. All raw cache readbacks and the three corrected 640×480
screenshots were checked against the corresponding USB reports.

###### Earlier qualification

The corrected active-IMEM tests were integrated on top of `a99a08b` and
built with the [pinned libdragon SDK](development.md#build-locally). ROM SHA-256
`0168a3fd5c192122ae975da14c4404ff06acdb55f3a0682701802235f39d1e80`.

###### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the
ROM from volatile USB after a 5.021-second power-off interval. The
controller fixture supplied neutral input on ports 1 through 4. The
cold batch completed all 368 rows with 180 exact matches, 108 timings
in range, 78 observations, and the expected breakpoint. ID 139
recorded the usual X7 `VI_CONTROL = 0x00013002` difference.

The CPU primed the separate DMEM transfer and started the sampler.
The RSP wrote SP_RD_LEN to launch the measured IMEM transfer. Both
final cursors, the full payload and the untouched IMEM guards passed
for all three arms at boot and on USB reruns.

| Arm | Busy brackets on boot / rerun | Qualifying brackets on boot / rerun | Result |
| --- | ---: | ---: | --- |
| 282 short | 1 / 1 | 0 / 0 | Unobserved |
| 283 long | 7 / 7 | 0 / 0 | Unobserved |
| 284 boundary | 7 / 7 | 1 / 1 | Both matched |

The boundary arm recorded DRAM `0x08a880` on both sides of MEM
`0x1478` at boot and on rerun. Both BUSY reads were set. These
addresses are 0x88 bytes past the respective starts `0x08a7f8`
and `0x13f0`. The standalone physical witness at DRAM `0x33b900`
and MEM `0x1cf8` used the same RSP launch and bracket schedule.
[Test schedule and standalone evidence](rsp.md#rsp-side-mem_addr-during-imem-dma)

###### Emulator comparison

Sealed Mupen v22 ran the same qualified ROM. It recorded zero busy
brackets in all three arms and passed the final controls.

The pinned ares v15 runner timed out in the existing DAC checks on the
full ROM. The diagnostic build with
`ACCU64_SKIP_TESTS='412 413 414 415 416 417'` completed with SHA-256
`ac6070910c5fd446f8a8033eab6a9de7377d9ba5096d763b3f61d1fc85cb87ee`.
It recorded 23 busy brackets each in the long and boundary arms, zero
qualifying brackets, and matching final cursors. The short arm
recorded zero busy brackets.

###### USB and optical verification

The cold report sent 26,128 bytes in 0.131 seconds. Reruns of IDs 24,
524, 282, 283, and 284 returned complete batches. ID 24 measured
129 Count within its 129–130 range. ID 524 recorded all four
controllers. The raw RSP brackets and three corrected 640×480
screenshots were checked against the corresponding USB reports.

###### Earlier CPU/RSP and timing qualification

The CPU-to-RSP cache publication tests were integrated on top of `e33dff4`
and built with the [pinned libdragon SDK](development.md#build-locally). ROM SHA-256
`e000f914d2f5cf918a1c0d7c8df73ec19db1cbb40bb429dabc61c546f34687c4`.

###### N64

An NTSC N64 with an Expansion Pak booted the ROM from volatile memory
on an EverDrive-64 X7 after 5.023 seconds powered off. The controller
fixture supplied neutral input on ports 1 through 4. The cold batch
completed all 365 rows with 180 exact matches, 108 timing results in
range, 75 observations, and the expected breakpoint. ID 139 recorded
the known X7 `VI_CONTROL = 0x00013002` difference.

IDs 279–281 matched on the cold boot and on their targeted USB reruns.
For the cached store, KSEG0 read `71946a1d` immediately. KSEG1 and the
RSP DMA both read `719435b2` before the target writeback and `71946a1d`
after it. The uncached store was immediately visible to DMA and left
the primed KSEG0 value stale until invalidate. Writing back the
neighboring line left the target's backing value and DMA payload old.
[Observed words and controls](rsp.md#cpu-to-rsp-cache-publication)

###### Same-ROM Mupen comparison

The sealed Mupen v22 bundle from the game comparison ran the same
Accu64 ROM. Its manifest SHA-256 was
`bd30bf0f629868a59061119a2a4086c32cb35e03a88a73c04cc690d7b56501a3`.
It returned `71946a1d` in all three views before and after writeback
in every arm. It also returned that value after invalidation, including
the neighboring-line control. The transfer payload guards and final
cursor, length, and PC checks all passed.

The separate game result recorded the backing alias only. Its N64 and
Mupen receipt SHA-256 values were
`328761ec663216c85921d6eb0e47c45c961020687d77e71cf3a598ee3c44efac` and
`0f1131d9a4486b439b8011023f43c24797b265e2f3bc5b61ed47eef5d5a049cd`.

###### USB and optical verification

The cold USB report sent 25,098 bytes in 0.123 seconds. Reruns of IDs 24,
524, 279, 280 and 281 each returned a complete batch. ID 24 measured
129 Count in its 129–130 range. ID 524 recorded all four controllers.
The three corrected 640×480 screenshots decoded to the corresponding
USB records for the batch 1 summary and first results page and the
batch 2 timing detail.

###### Earlier LW, SP DMA, and COP1 qualification

The timing tests were integrated on top of `5a07edf` and built with the
[pinned libdragon SDK](development.md#build-locally). The tested ROM SHA-256 was
`533eb2e92952e599eb94b1914e3e965dca81a40108b92b973556001fd62159cf`.

###### N64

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

###### LW refill calibration and holdout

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
[Schedule and fixture identities](cpu.md#lw-refill-history-and-load-use-timing)

###### Same-ROM Mupen comparison

The pinned Mupen v21 executable components ran the same integrated ROM.
The isolated excess was 48 CPU clocks and the ordered excess
was 47.01 CPU clocks per line. The interleave effect was
−1 Count, −377.5 Count from the band midpoint. The hot
follower cost was +63.5 Count and stayed in range. The effect on cold
excess was zero, +71.5 Count from its band midpoint.

###### USB and optical verification

The pictured cold boot sent 24,460 bytes of text in 0.120 seconds.
USB reruns of IDs 24 and 524 returned complete batches. ID 24 measured
129 Count, and ID 524 recorded all four controllers. The targeted
LW timing reruns returned complete batches. The three corrected
640×480 screenshots agreed with the USB reports for the cold-boot
summary, first results page and batch 2 timing detail.

###### Earlier long SP DMA and COP1 qualification

The long SP DMA ROM was built with the [pinned libdragon SDK](development.md#build-locally)
from the Accu64 timing changes based on `3ec0294`. A clean rebuild
reproduced the compressed ROM byte for byte. ROM SHA-256
`49c3824f213611aadf81ef9007732caf58353d5fa3289b19601cd51f66e60cd6`.

###### N64

The ROM was uploaded to volatile memory on an EverDrive-64 X7 connected
to an NTSC N64 with an Expansion Pak. Two cold boots used an off interval
of 5.030 seconds. The controller fixture supplied neutral input on
ports 1 through 4.

| Cold-boot result | Count |
| --- | ---: |
| Exact matches | 177 |
| Exact differences | 1 |
| Timing in range | 93 |
| Observations recorded | 75 |
| Observations missing | 0 |
| Expected faults | 1 |
| Other faults, skipped, or pending | 0 |

Both cold boots completed all 347 rows. The EverDrive boot check (ID 139)
recorded the known `VI_CONTROL = 0x00013002` difference. The expected
CPU breakpoint, recovery sentinel, controller checks, PI address check,
short SP DMA and final stride controls all completed. The relocated
SDC1 clean-conflict arm stayed within its recalibrated band.
[Boot checks](boot.md) · [COP1 timing](cpu.md) · [RSP controls](rsp.md)

###### Long RSP DMA

Both progress rows matched on two cold boots and three targeted USB
reruns per bank after each boot. The table covers all eight independent
launches per bank. The Count columns span the earliest opening to the
latest closing timestamp. The data columns span the two DRAM cursor
reads in each bracket after removing stride gaps.

| Checkpoint, Count | DMEM bracket, Count | DMEM payload bytes | IMEM bracket, Count | IMEM payload bytes |
| ---: | ---: | ---: | ---: | ---: |
| 1,024 | 1,090–1,194 | 8,704–9,216 | 1,063–1,181 | 8,448–9,344 |
| 6,144 | 6,149–6,211 | 50,944–51,448 | 6,149–6,212 | 51,192–52,088 |
| 14,336 | 14,341–14,406 | 120,832–121,344 | 14,341–14,403 | 120,832–121,728 |
| 22,528 | 22,534–22,599 | 190,472–191,112 | 22,534–22,599 | 190,472–191,752 |
| Drained | 31,049–31,162 | 262,144 | 30,930–31,194 | 262,144 |

All active brackets recorded BUSY at both status reads. Across the five
checkpoints the CPU's five register reads took 57–102 Count per bracket.
The RSP's early DMEM load returned the guard `0xae814acd` with
`SP_STATUS = 0x04` on both sides. Both banks reached the terminal DRAM
cursor and returned the full tagged final row. A pilot probe that added a
CPU payload read spanned +1,114 to +30,805 Count on its first DMEM sample
because that read waited for the transfer to complete. The main results
retain each actual Count and MMIO read in the USB report.
[Test schedules and diagnostics](rsp.md#progressive-long-reads)

###### Same-ROM Mupen comparison

The exact COP1-cache Mupen movie bundle, manifest SHA-256
`bd30bf0f629868a59061119a2a4086c32cb35e03a88a73c04cc690d7b56501a3`,
ran the same Accu64 ROM. At +1,099 Count for DMEM and +1,055 Count for
IMEM it already reported cleared BUSY and the terminal cursor. The early
DMEM load returned the final tag `0x684d1fb7` with BUSY clear on both
sides. The terminal payload and address checks passed. The complete
failure bitmaps were `0x6c` for DMEM and `0x4c` for IMEM.

###### USB and optical verification

The screenshot boot sent 23,523 bytes of text in 0.108 seconds from
the first bytes to the end marker. USB reruns of IDs 24 and 524 returned
complete batches. ID 24 measured 130 Count against its 129–130 range.
ID 524 recorded all four controllers. The six progress reruns returned
complete batches and updated the selected row's raw trace.

The three corrected 640×480 captures show the cold-boot summary and
first results page from batch 1, and the ID 24 timing detail from batch 2.
All three optical grids agreed with the corresponding USB report.

###### Earlier COP1 qualification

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
[CPU test schedules and physical references](cpu.md)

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
