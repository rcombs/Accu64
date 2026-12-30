# RSP execution qualification

[Qualification overview](../qualification.md) · [Test documentation](../rsp.md)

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

[Fixture and decoder](../rsp.md#scalar-lh-and-lw-before-an-imem-read)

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

[Fixture and decoder](../rsp.md#fixed-layout-first-fetch-phase-sweep)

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

[Fixture and decoder](../rsp.md#self-overwriting-imem-wait-loop)

## RSP scalar store aliases

ID 233 produced the same thirteen observations in two independent
cold NTSC N64 boots of the standard cartridge and a separate
focused boot. The standard ROM SHA-256 is
`240f5c032b3eab306a827ffcbd8fe6e6c5a8f1c058eec708641a1992fbdc4fda`.
TAS-Mini used its Expansion Pak, EverDrive-64 X7, four neutral
controllers and libdragon `e356bf3f56f7`.
[Fixture](../rsp.md#scalar-store-opcode-aliases)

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
[Archived hardware rows](../../tests/fixtures/rsp-scalar-store-n64.txt)

The host checker uses the archived matrix to verify all 39
previously recorded #233 arms, with a separate check for the
tagged BREAK and ACK. The extra alignment coverage belongs to
the archived hardware fixture. The comparison runs offline.
[Host checker](../../tools/check_rsp_store_alias.py)

## SP status IO_FULL from CPU IMEM stores

ID 1034 isolates SP_STATUS bit 4 with the RSP halted and
SP DMA idle. The motivating standalone WatchLo ROM reported
`00000011` on the pre-arm read after a status reset, PC write,
two IMEM stores and SYNC. Its raw packet SHA-256 is
`9834dee8019c2d7bb1d789cd21f3739f84d5c444863f7437a66204a076c4afa2`.
The independent Accu64 fixture uses private SP words and
never arms WatchLo. [Access matrix](../rsp.md#cpu-io-and-sp_statusio_full)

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
controllers. [Fixture](../rsp.md#prior-rdp-completion-at-sp-release)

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

[Fixture and decoder](../rsp.md#dma-idle-rsp-loop-and-straight-line-pacing)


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
[Fixture](../rsp.md#dma-idle-break-and-branch-loop-length)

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
[Fixture](../rsp.md#dma-idle-branch-release-phase)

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
observations. [Fixture](../rsp.md#ordinary-dma-prefix-to-break)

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

## IMEM cursor observer controls

Source `31bfee9`, including the graphics-yield controls below, was checked
on the NTSC N64 with Expansion Pak, EverDrive-64 X7 and four neutral
controllers using the pinned SDK. The console-tested ROM SHA-256 is
`0d4bb22d347098a0ae24f39a63010f6244a299ea78d6bbd8e7368c263333f9dd`.

396 passed cold, targeted and full warm reruns. All nine polling and nine
Count-only samples measured 26,400 payload bytes; all nine paired contrasts
were zero. Both complete batches had 643 rows. The standard 24/524 USB checks
and 14 targeted reruns completed, and 15 refresh cohorts replayed correctly.
[Controls and narrower bands](../imem-cursor.md) ·
[Calibration and prior holdouts](../../tests/fixtures/cursor-state.json)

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
[Standalone schedule](../rsp.md#sig2-clear-break-with-a-graphics-completion-pending)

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
[Standalone schedule](../rsp.md#same-address-branch-during-wrapping-imem-dma)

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
[Matched RSP schedule](../rsp.md#retirement-under-the-id-396-imem-transfer)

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

### Checkpoint alias exposed by the SIM1 link

The SIM1 calibration link moved the CPU checkpoint table from
`0x80076fd0` to `0x80077010` with the timed instructions at the
same addresses. The cohort-one taken-poll record's FULL upper
stamp at `0x80125014` then shared D-cache index `0x1010` with
the table. The poll reads both lines repeatedly while the SP
transfer is active. The table placement and live result account
for the extra cache traffic in that sample.

The early-poll taken cursor fell from +26,800 bytes to +14,744
and +14,872 in the two candidate batches. The straight stream
stayed at +24,624. The delay-through-12,000 observer retained
+2,176 for the same pair. The same-lease main capture retained
all six +2,176-byte comparisons.

The repaired poll derives both deadlines in registers. Its cold
Default and warm ALL batches each measure +2,176 for all six
taken-minus-linear comparisons inside the original +1,024 to
+3,328-byte band. Both observers, the raw timing trace, and all
functional guards remain active. A separate cold control moved
the result array by 64 bytes and again measured six +2,176-byte
comparisons. All 1,318 rows passed on that control. Its ROM
SHA-256 is `fbcd743a729846eb74d419130df194198356dc21e23e768aeac6c991ff2b9194`.
The full transcripts and
linked instructions are archived with SIM1 at
`Accu64Validation/runs/83795473c2266f5797e19df3faf0a489a5128edf2d8b21bccec9ba58c79ff0f9/`.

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
[Standalone schedule](../rsp.md#adjacent-scalar-producers-at-one-imem-boundary)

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
[ID 393 schedule](../rsp.md#queued-write-during-a-maximal-imem-read)

Qualification USB wire SHA-256 `7c5a82c00af49a16467848bf108018228d40696e5d4cc1b22970905d8dbe7d7b`.
Holdout USB wire SHA-256 `4e218000a886e1bd9b65d525c369173894befd0f5f169f09244d02aa992c953d`.
Layout pilot ROM SHA-256 `9878885074fe26f487096b8e406ab97ac778a131c76856fc736473641d89cf04`.
Layout pilot wire SHA-256 `c54c96aed6c6414b59bedaf8c93e84ad9e1464ef5d414e1a408c1134fc030317`.
ares RAM packet SHA-256 `932e1c543e07134fbb006b63063d968a0e99350130572ce77dd11a54e9effd89`.
Mupen RAM packet SHA-256 `e3abce3cdd9db386439c7a3a64451dd790d7eab7de7148781f51f7c0bed5656d`.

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
[Standalone schedule](../rsp.md#fetch-position-and-dpc-offer-before-a-queued-write)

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
[Standalone schedule](../rsp.md#scheduler-timing-with-scratch-data-at-dmem-fc0)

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
[Standalone schedule](../rsp.md#serial-dma-before-a-wrapping-dmem-read)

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
[Standalone schedule](../rsp.md#successive-break-notifications-during-imem-dma-with-prior-and-later-dp)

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
[Fixture and geometry](../rsp.md#rsp-operand-visibility-within-a-wrapping-imem-row)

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
[Fixture and geometry](../rsp.md#the-next-fetch-during-a-maximal-wrapping-imem-read)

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
[Standalone schedule](../rdp.md#active-imem-overlay-before-dpc-admission)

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

## RSP branch completion at two CPU polling cadences

Test 1025 retains its original RSP instruction bodies and path
checksums. On console, every matched taken-minus-untaken bracket
fit the accepted interval at both cadences. Spacing the CPU reads
widened the observed brackets. The table gives CP0 Count across
both controller configurations.
[Test body and acceptance ranges](../rsp.md#scalar-addiu-to-branch-issue-timing)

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
[Test body and acceptance ranges](../rsp.md#scalar-addiu-to-branch-issue-timing)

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

## CPU timing during RSP execution and DMA

Tests 298 and 299 were integrated on top of `ec17341` using the
[pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `def936ae985aa593fda4797818081ec1fdf0c2d3da7e6e16d73b0c59732e3f18`.

### N64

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
[Test schedule](../rsp.md#cpu-timing-with-a-resident-rsp-or-sp-dma)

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

### Emulator comparison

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

### USB and optical verification

The first cold report sent 50,876 bytes in 0.248 seconds.
USB round trips for IDs 24, 524, 298, 299, and 546 completed on
both boots. Raw SP witnesses and paired timings were checked
against the result rows. The three corrected 640×480 optical
packets matched the corresponding USB reports.

## Resident RSP deadlines under CPU foreground work

ID 1516 ran on two cold boots of an NTSC N64 with an Expansion Pak,
direct SummerCart64 boot, libdragon `e356bf3f56f7`, the four-port
900-cycle Teensy receiver, and an isolated 4 Kbit EEPROM. Power was
cut for 30.739 and 30.787 seconds. The first boot used the startup
scope. The second ran after the integrated cold, warm and shuffled
batches. The scored ROM and archive SHA-256 is
`3a676fa840a1a0f916c067f80ec70d8508669c071316e4155abf622902c7b658`.
Both boots passed 640 visits. The copied CPU body at `801A8000` has
SHA-256 `33da1c505c811b90152123e7f8c6ba338cc50d304ec4ce840ede8aabc8ad793b`.
The 56-byte program at IMEM `520` has SHA-256
`8f136c5b83fdafe67d7cc46b7aca4330610f412d1140608293ccbd7958c2500d`.
The first and second raw packets have SHA-256
`9079f1a36b427dda52487f57d34283750e3ad3611b53808323a1e55bfeb70a9b`
and `02bc73d66124c3721fca818a7af2ad2468de33e86078b53694d0ed758f65ddaf`.
[Fixture](../rsp.md#resident-rsp-deadlines-under-cpu-foreground-work)

| CPU workload | Release to SIG0 Count | Release to raw MI.SP Count | CPU blocks at nominal +49,152 Count |
| --- | ---: | ---: | ---: |
| Cached compute | 24,572 to 24,599 | 49,132 to 49,167 | 3,633 |
| Two hot lines | 24,572 to 24,600 | 49,144 to 49,167 | 3,383 |
| Same-index clean refills | 24,539 to 24,622 | 49,107 to 49,213 | 875 to 876 |
| Sparse MI polling | 24,565 to 24,593 | 49,150 to 49,172 | 3,580 |

Each timing row encloses the clear-to-set observations from two target
release offsets and two reciprocal visits on each boot. Samples for
SIG0 and MI.SP come from separate launches. All 24 signed workload-minus-
compute intervals on each boot include zero when paired at intersecting
release apertures. The refill arm gives the widest observation because
it reaches the tap after finishing a load block. All runs verify the RSP
result, BREAK, unchanged DMA registers, idle DPC and the raw MI.SP ACK.
DPC_STATUS is `080` on the console and `0A8` in both emulator packets.

| Foreground workload minus compute | SIG0 Count | MI.SP Count |
| --- | ---: | ---: |
| Two hot lines | -27 to +28 | -23 to +35 |
| Same-index clean refills | -60 to +49 | -60 to +81 |
| Sparse MI polling | -34 to +20 | -17 to +40 |

The exact ROM was replayed on the selected ares and Mupen64Plus
reference builds with scoped command bridges. The reference lock is
`d689a213eab573c0da41e1e88065dbcec6d59cb06f7f96eb4a7925282f7bd8bb`.
Ares matched all 640 visits. The selected Mupen64Plus build
`8afeca9a5272e4ef35cb34f9d49ed37d74f7642db19bab3be5c270817babb4d6`
reproduced the terminal and ACK witnesses and failed the timing grade
in 304 visits. Its release-to-raw-MI.SP residual at matched releases
was -45,090 to -32,676 Count. Its earlier event bracket is wider because
the nominal fine taps surround the physical deadlines. The archive
retains each raw packet, the signed bounds, the exact loaded emulator
component hashes and the full transcripts.

Ares raw SHA-256 `fea8a78b597ba789952d0291a215d8e536d2188d518184a12026b5a166b9ba79`.
Mupen64Plus raw SHA-256 `966c7b87d2cf2ad1fcc46ae0f1c0e04f58658a661c13366004e84a8e24e4c6c6`.

## DP FullSync and SP interrupt delivery

The three controls were integrated on top of `c3c4ace` using the
[pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `67cd829d3437600109536a37a8ce39011e02694f3aed51853f06482d67337ea9`.

### N64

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
[Test schedule](../rsp.md#dp-fullsync-with-two-sp-interrupts)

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

### Emulator comparison

Sealed Mupen v22 ran the same ROM. Its MI bits and callback order
matched all three arms. DMA BUSY was clear at every staging and
callback sample, so each row differed in its DMA status checks.

### USB and optical verification

The first cold report sent 45,581 bytes in 0.217 seconds.
USB round trips for IDs 24, 524, and 295–297 completed on both
boots. All raw bracket and callback fields and the three corrected
640×480 optical packets were checked against the USB reports.

## Resident vector issue and local dependencies

The RVI1 parameter of #1516 uses the original warmed CPU sampler
and a 16-word resident loop at SP IMEM `0558`. Two independent
direct SummerCart64 NTSC Expansion Pak cold calibration boots
completed 1,248 one-shot launches each. Both used an empty VI
window and stopped VI on halfline 192. The saved raw samples
retain the two release phases, last-clear and first-set brackets
for SIG0 and raw MI.SP, terminal PC and ACK, final vector lanes,
accumulator slices and local memory guards.

| Signed pair of matching visits | SIG0 Count | Raw MI.SP Count |
| --- | ---: | ---: |
| Vector minus scalar | −419…−353 | −807…−736 |
| Scalar/vector minus scalar | −3,098…−3,044 | −6,179…−6,107 |
| Dependent minus independent VMADN/VMADH | +9,188…+9,256 | +18,395…+18,479 |
| Immediate minus spaced LQV use | +1,515…+1,582 | +3,036…+3,107 |

The opposite mixed ordering gives the same acceleration. The
reciprocal ADDIU/VXOR, LW/VXOR and ADDIU/SQV intervals all span
zero. The comparison reuses the same loop and marker PCs and
holds the local operand addresses fixed.

On selected ares, all 96 same-key edge intervals intersect each
calibration capture, including both dependency comparisons. On
selected Mupen64Plus, all final data and IRQ witnesses agree.
SIG0 reaches 1,989–2,031 Count across the kernels and the signed
dependency intervals span zero. It fails the throughput grade
and exports all 96 groups.

The configured calibration ROM SHA-256 is
`ad4e33f7d1a43dfab1b9fd54c694d88eaa708d71e5a37a6d70609d4436ef4963`.
The two cold raw packets have SHA-256
`ba9a9e7372d1e22837a4a30c6da9e99742330d02c350988b3eedafab1a511c9f`
and `c104aac07911123996d57b382e09f21ad6036975279cd1953c8753e9f01c4249`.
The selected reference lock SHA-256 is
`808a53cbb24fe98082fe7f9ac579aba6294d051cf545b7b978627af4cef112b0`.
[Fixture and decoder](../rsp.md#resident-vector-issue-and-local-dependencies)

A third cold boot on the final graded ROM passed all 1,248 launches
and all 96 timing bands. Its signed MAC and LQV bounds remain in
the two calibration envelopes above. All 96 selected ares intervals
also overlap this third capture. The calibrated grade runs after
collection. The installed CPU body, RSP worker, and all 12 kernel
images were byte-identical between the calibration and graded ELFs.

| Final artifact | SHA-256 |
| --- | --- |
| Scoped ROM | `399755b29fe10b0c270d4e50e88abd7d3541af8bab057e45eb9724c06642ef17` |
| Direct third cold packet | `87bc3a33b499334ff469fd0adec0ea2d258e7c23b4d4fa80ea56f15ff448f978` |
| Selected ares packet | `9f81344ff74247a5ef6bf08368f5ddfea96e210d736be03c1daac8a23dc81b4d` |
| Selected Mupen64Plus packet | `0e93f5d4345d0fd43c7028ca574afd9ff65d373c27a28587b819cd4d45c8fc03` |

The signed pairs, exact ROMs and packets are archived under the
unconfigured integrated ROM SHA-256
`6910f839fca1a6da92fa8565ad5120db797c571226a735bcca443c92c86017fe`.

## Resident vector issue with mapped DMA

The RVD1 deadline profile passed 1,664 visits on each of two
independent cold direct NTSC SummerCart64 boots with Expansion Pak.
The resident IMEM body, operands, SIG0 and BREAK are those of
RVI1. The sampler warmed at `801A8000` and kept the CPU off RDRAM
through the worker. Video was stopped after alignment to halfline
192 with an empty scanout window. The two chronological slots
registered a signed SP-minus-DPC CPU offer interval of −5…−3 or
+3…+5 Count when close, and −25…−23 or +23…+25 when separated.

The 128 same-key central and terminal brackets intersect across
the two boots. The following envelopes cover the signed
phase-overlapping intervals for 16 cohorts per worker and edge
over the two boots. Each individual interval includes zero.

| Worker | Edge | Quiet | SP minus quiet | DPC minus quiet | Both minus quiet |
| --- | --- | ---: | ---: | ---: | ---: |
| Independent MAC | SIG0 | 7302…7321 | −19…+19 | −19…+19 | −19…+19 |
| Independent MAC | Raw MI.SP | 14612…14634 | −22…+22 | −22…+22 | −22…+22 |
| Adjacent LQV | SIG0 | 10762…10782 | −20…+20 | −20…+20 | −20…+20 |
| Adjacent LQV | Raw MI.SP | 21520…21541 | −21…+31 | −21…+21 | −21…+31 |

All values are in CP0 Count. The result leaves any shorter
worker delay unresolved within the captured release and
one-shot observation intervals.

Each of the two MAC and two LQV progress boots passed all 1,344
visits. In the joint arms, every worker/boot has eight two-sided
SP BUSY retirement intervals. They span +100…194 Count from
release. Four of eight cohorts bound the first public SP cursor
advance on both sides. Six of eight bound first DPC CURRENT
progress. Three cohorts per worker and boot have a visible SP
cursor advance before DPC CURRENT. The observation intervals
are disjoint, and corresponding offer brackets intersect across
the separate observers. The other orderings
remain unresolved.

In the close SP-first cohort with a different RDRAM page,
the first DPC CURRENT advance is +16…+87 Count later with
SP active than with DPC alone across both workers and boots.
The corresponding sealed emulator contrasts include zero.
The CPU DMEM taps return new data in all joint first and last
word visits, with 14…70 Count read apertures on hardware.
The cursor joins describe public progress. The independent
observations leave the underlying grant clocks and the exact
DMEM publication time unresolved.

The sealed ares and Mupen stacks completed all three profiles with
zero guest flags. All 128 RVD1 ares deadline brackets intersect on
each physical boot. Mupen intersects 111 and 113. The selected
reference lock SHA-256 is
`75c8a87ad38612cfa6822af29d9f965a2f0bedaab236e88f15a38d99eaaa6649`.

The complete configured cartridges, raw packets and signed
phase comparisons are archived under the integrated ROM SHA-256
`a83dcd5fba801cd0c0821dcfe877483a7d3486d729435e19a4422321b11d591c`.
[Fixture and decoder](../rsp.md#resident-vector-issue-with-mapped-dma)

## Resident SP completion at a live VI compare

RVC1 passed 384 visits on each of two independent cold direct NTSC
SummerCart64 boots with Expansion Pak. The existing RVD1 deadline
profile passed 1,664 visits on a separate direct cold boot of the
same integrated build. RVC1 used a live VI compare at halfline 192
with H_START closed and an empty vertical window. Both worker bodies
retained their RVD1 instruction addresses and input data. The quiet
calibration set the common release schedule for quiet and DMA visits.

| RVC1 IRQ visit outcome | Cold A | Cold B | Selected ares | Selected Mupen64Plus |
| --- | ---: | ---: | ---: | ---: |
| Ordinary completion | 67 | 68 | 60 | 38 |
| SIG0 written after the last poll | 14 | 15 | 8 | 9 |
| SIG0 consumed on the final poll | 27 | 25 | 40 | 58 |
| Partial yield | 20 | 20 | 20 | 23 |

In the late-offer cases, the handler sampled SP running and wrote
SIG0, then the worker reported the full iteration count without
consuming it. The physical late-offer SIG0 readback bracket spans
+23…+189 Count from raw VI across both boots. For partial yields,
post-handler raw MI.SP spans +37…+485 Count from raw VI. In the
corresponding dry BREAK visits, MI.SP spans +310…+876 Count.
These are envelopes of signed, release-matched intervals. The
independent dry observations resolve 46 SP-first and 127 VI-first
orders across the two boots. The other 83 edge brackets overlap.

On both physical boots the first partial yield occurred at programmed
release skew +384 Count for MAC and +512 for LQV, with and without
the 320-byte DMA. Skew is relative to each worker's measured quiet
calibration. The two sealed references pass the same functional
checks. Mupen's quiet arms first yield at +288 and +384 Count for
MAC and LQV, respectively. Ares matches the physical programmed
first-yield skews. The signed intervals and acceptance counts remain
available per visit.

The cold mailbox ROM SHA-256 is
`3783b495d9fba45b628e70d7a37c60a92638d8a3e785b71d5b3c8708de4c508e`.
The selected reference lock SHA-256 is
`4360ac892507c9d2f55c2b67850d839d84d1c33bf8c1d68684f2d0a04cb5d67d`.
The exact ROMs, packets and decoder are archived under the measured
integrated ROM SHA-256
`221b822a4475344386ef08cb48ca7ee9466ddb2a2a7088b9acf7afa9819b9346`.
[Fixture and decoder](../rsp.md#resident-sp-completion-at-a-live-vi-compare)

## MI and SP register access around the resident handler

RVA1 passed 560 visits on each of two independent cold direct NTSC
SummerCart64 boots with Expansion Pak. The physical SP release opened
196 Count after the beam bracket closed, and the measured block
opened at +387 Count on every visit. The scope compares IRQ-disabled
kernel code with EXL clear or deliberately set. The original RVC1
instructions and captures remain the exception-entry control.

| All operations enabled | Direct SC64 | Selected ares | Selected Mupen64Plus |
| --- | ---: | ---: | ---: |
| MI_INTR load and use, stopped width 320 | 7–8 | 7–8 | 1–2 |
| MI_INTR load and use, other video modes | 7–8 | 11–12 | 1–2 |
| SP_STATUS load and use, stopped or closed | 13 | 11–12 | 13–14 |
| SP_STATUS load and use, visible | 13–15 | 11–12 | 13–14 |
| SET_SIG0 write slot | 1 | 1 | 1 |
| SYNC slot | 1 | 1 | 1 |
| SP_STATUS readback and use | 13–15 | 11–12 | 13–14 |

All times are in CP0 Count and include the timestamp scaffold and
dependent use where applicable. The physical live-minus-stopped MI
interval is −1…+1 Count at either VI width. At width 320, ares measures
+3…+5 Count. The physical EXL-minus-IE-masked MI interval is −1…+1
Count at the matched openings. The pending-minus-clear and
running-minus-parked MI comparisons also span −1…+1.

On hardware the access-minus-sham contrasts are +5…+7 Count for MI,
+11…+14 for SP_STATUS and +11…+14 for readback. The
isolated SET_SIG0 and SYNC contrasts are zero at Count resolution.
All 80 SYNC-sham visits on each boot still read back SIG0 and retain
the settled latch. Those samples bound the combined instruction path
and leave sub-Count publication unresolved.

Both selected references pass the 560 functional visits. The cold
mailbox ROM SHA-256 is
`7d9c44f87f978e893cb1015d9cb5958034ddc4c9bb3cdc3acab4616d10737570`.
The selected lock is
`4360ac892507c9d2f55c2b67850d839d84d1c33bf8c1d68684f2d0a04cb5d67d`.
The raw packets, layout check and signed comparisons are archived
under measured integrated ROM SHA-256
`27101ca0d517d27e81c5153214cb88a6d63c92c1d5c82c68c48392489f32544e`.
[Fixture and decoder](../rsp.md#mi-and-sp-register-access-around-the-resident-handler)

## SP_STATUS return and dependent issue

RSD1 passed 256 visits on each of two independent direct NTSC
SummerCart64 cold boots with Expansion Pak. Every physical SP
release opened +196 Count from the upper beam anchor. The SP_STATUS
load opened at +388…+389 Count. The same cached load PC and the same
release, beam poll and Count gate serve each consumer and sham.
Both selected references pass all 256 functional visits.

| CPU bracket in Count | Direct SC64 | Selected ares | Selected Mupen64Plus |
| --- | ---: | ---: | ---: |
| Isolated LW to the Count stamp before ANDI | 11–12 | 11 | 13 |
| Isolated LW through adjacent dependent ANDI | 12–13 | 11–12 | 13–14 |
| Isolated LW through adjacent independent ANDI | 12–13 | 11–12 | 13–14 |
| Isolated LW through dependent ANDI after one independent slot | 12–13 | 12 | 14 |
| SET_SIG0 readback LW to the Count stamp before ANDI | 13–14 | 11 | 13 |
| SET_SIG0 readback LW through adjacent dependent ANDI | 14–15 | 11–12 | 13–14 |

On both boots the adjacent-independent minus adjacent-dependent
contrast is −1…0 Count in the matched raw visits. The corresponding
independent-gap contrast is −1…+1 Count. The explicit pre-use stamp
through the following ANDI and close takes one Count in every
visit, including the shams.

The phase-matched SET_SIG0 readback minus isolated load contrast
is +1…+3 Count at the pre-use cut on hardware and zero on both
references. The same hardware contrast through adjacent dependent
ANDI is +1…+3 Count. The references each span −1…+1 at that cut.
The physical EXL-minus-IE-masked differences at the pre-use cut
and at the adjacent dependent close each span −1…+1 Count.
The pre-use stamp is a CPU observation, and the independent
exception-entry and device-service timing remains in RVC1.

The rebuilt RVA1 and RVC1 holdouts pass all 560 and 384 functional
visits on each sealed reference. Their installed launcher and
worker instruction images match the prior linked builds byte for
byte. The scoped ROM SHA-256 is
`78566ce510b5359da7f3637b2d0e12beb104dc8bdb602aec2e7341ee24343827`.
The selected lock is
`4360ac892507c9d2f55c2b67850d839d84d1c33bf8c1d68684f2d0a04cb5d67d`.
Raw packets, compiled instructions, and signed matched comparisons
are archived under integrated ROM SHA-256
`a9ce3641449f2b7f54bfbfa34f52b3885a4c9ed964a04e6ee5abe4be6d222ab9`.
[Fixture and decoder](../rsp.md#sp_status-return-and-dependent-issue)

## SP_STATUS command-to-read spacing

RSB1 passed 1,040 visits on each of two independent cold direct
NTSC SummerCart64 boots with Expansion Pak. All 260 quartets per
boot have intersecting release, offer and load apertures. The
realized SP release and offer openings are +196 and +387 Count
from the upper beam anchor in every physical visit.

| Route | Offer opening to load opening in Count | Physical readback return in Count | Physical sham-adjusted difference |
| --- | ---: | ---: | ---: |
| Direct | 2 | 13–14 | +1…+3 |
| Zero-NOP detour | 3 | 12–13 | 0…+2 |
| One-NOP detour | 3–4 | 11–12 | −1…+1 |
| Two-NOP detour | 4 | 11–12 | −1…+1 |
| Four-NOP detour | 5 | 11–12 | −1…+1 |
| Eight-NOP detour | 7 | 11–12 | −1…+1 |
| Sixteen-NOP detour | 11 | 11–12 | −1…+1 |
| Thirty-two-NOP detour | 19 | 11–12 | −1…+1 |

The isolated return bracket is 11–12 Count across the physical
routes. The 80 direct quartets match the actual load age and
store-to-read Count in all four legs. Their excess includes
SET_SIG0 from either state, CLR_SIG0, and zero commands from
either state. It also appears while SP is running and with
SYNC replaced by NOP. All 104 physical switching-command
readback visits per boot sampled the final SIG0 state.

The shortest detour changes the write's control-flow position
as well as the elapsed interval. The observed reduction bounds
the two measured routes. The exact internal recognition window
remains unresolved. The longer detours keep the same paths and
vary the number of independent NOPs executed.

Both sealed references pass the 1,040 functional visits and have
zero sham-adjusted excess in all 260 matched quartets each.
They also pass the 256 functional RSD1 holdout visits on the
rebuilt integrated ROM. The original RSD1 launcher, measured
words and consumer patches match the prior linked layout.

The scope ROM SHA-256 is
`17f38d9fe1b52b41144f581b205a9b783b4c3d6ffe0967f70660f04960680b5c`.
The selected reference lock is
`4360ac892507c9d2f55c2b67850d839d84d1c33bf8c1d68684f2d0a04cb5d67d`.
The raw packets, fixed-PC disassembly and signed quartets are
archived under integrated ROM SHA-256
`e9c7ff1e82d63ca5844edaf8e8665fc00df3623b8373c7431599d8b0540d2c5e`.
[Fixture and decoder](../rsp.md#sp_status-command-to-read-spacing)

## Fixed resident SIG0 and release apertures

RVP1 passed 1,664 visits per cold direct NTSC SummerCart64 boot
with Expansion Pak. The four measured release openings are
+261, +262, +263 and +264 Count from the upper beam anchor on
both boots. Each release write bracket is two Count wide.
The negative HALT taps span −38…−19 Count from release across
the cohorts. The earliest positive SP_STATUS tap apertures
span +6…+21 Count, including the read latency. The two selected
references pass all 1,664 visits and return the same HALT states.

| Observation | Direct SC64 aperture envelope in Count |
| --- | ---: |
| MAC original SIG0 | 7303–7325 |
| LQV original SIG0 | 10753–10785 |
| MAC midpoint DMEM marker | 3653–3678 |
| LQV midpoint DMEM marker | 5383–5415 |
| MAC original raw MI.SP | 14563–14634 |
| LQV original raw MI.SP | 21470–21544 |

Each envelope covers quiet and close SP-first, different-page
visits on the two boots. The marker-minus-split-sham SIG0
interval includes zero in all 32 paired cohorts per boot.
The split work retains the original 512 iterations per pass.
Each joint +112 Count CURRENT tap sees 16 or 24 bytes fetched,
and all +248 taps see the full 320 bytes.

In the quiet LQV phase-zero visit at measured release age +261,
both original-console boots return the marker sentinel inside
[5383, 5400] Count. Selected Mupen returns the posted marker in
that identical bracket. Across the two boots Mupen differs at
18 of 112 phase-matched LQV marker taps per boot, 19 and 20 of
176 original LQV SIG0 taps, and zero of 48 original LQV MI.SP
taps. The respective MAC differences are 16 of 112, 24 of 176
and zero of 48 on each boot. Every paired edge bracket still
intersects. The discrepancy is observable at the local midpoint
before SIG0. The actual first RSP issue and internal DMEM
publication clocks remain unresolved.

Ares and Mupen both pass the original 1,664-visit RVD1 deadline
profile on the rebuilt package. The linked original sampler,
worker and vector bodies are byte-identical to the previous
release. The RVP1 mailbox ROM SHA-256 is
`932dcb63f3b10c5a19215c0bd2d6e9bd3d3677304fb43c5f3133fdb9934bce1f`.
The selected lock is
`4360ac892507c9d2f55c2b67850d839d84d1c33bf8c1d68684f2d0a04cb5d67d`.
Raw packets, realized apertures and signed comparisons are
archived under integrated ROM SHA-256
`851f5e188bfc5f623c6ced7148808dd80db2e2279d608fa9fdb24045e8ce7d47`.
[Fixture and decoder](../rsp.md#fixed-resident-sig0-and-release-apertures)

## First resident retirement and two loop lengths

RFR1 ran 1,160 visits on each of two independently cold-booted direct
SummerCart64 captures and on the selected ares and Mupen stacks. It uses
the warmed RVP1 CPU load at `0x801a8284` for separate DMEM, SP_STATUS
and raw MI.SP visits. Pre-release controls see HALT and the DMEM
sentinel. The first and later stores share DMEM address `0x170`.
The later store follows six scalar instructions.

In the quick DMEM aperture of +1 through +18 Count, each console
returns the first-instruction marker in eight of eight visits. All
eight later-store visits and all eight sham visits retain the sentinel.
The quick SP_STATUS visits return `0x40` and the separate MI.SP visits
return clear for all three workers. Within intersecting apertures,
selected Mupen returns the marker for both store positions, SP_STATUS
`0x43` and asserted MI.SP. Selected ares agrees on STATUS, MI.SP and
the later and sham words. It returns the first marker in five of eight
visits, with its quick DMEM observations spanning +1 through +14 Count.
The independent read apertures bound the external observations.
They leave the precise RSP issue and local-store publication edges open.

| Quiet worker | Direct SC64 release-to-SIG0 aperture, Count | Mupen minus SC64 bracket midpoints, Count |
| --- | ---: | ---: |
| MAC, 256 iterations | 3653–3675 | −15.5…−14 |
| MAC, 512 iterations | 7303–7325 | −9.5…−7 |
| LQV, 256 iterations | 5383–5405 | −16…−14 |
| LQV, 512 iterations | 10753–10779 | −15…−13 |

Both lengths run the same warmed vector body. The LQV lead at SIG0 is
similar at both lengths. The packet keeps separate BREAK/MI.SP
brackets, release phases, tap values and settled guards.

The original RVP1 CPU and split images and the RVI/RVD RSP images
are byte-identical to the parent build. The RVP1 and RVI1 scoped
controls still complete on both selected stacks. The RFR1 cold mailbox
ROM SHA-256 is
`bb5732f46c94edce28094cad6b03a8b9ba79e34cd92a79d30c0ffeda9b4ecac6`,
under selected lock
`4360ac892507c9d2f55c2b67850d839d84d1c33bf8c1d68684f2d0a04cb5d67d`.
The two cold packets, sealed emulator packets and signed intervals
are archived under integrated ROM SHA-256
`0e3e061145806bbd46a47e3a0671e7c879ab784521974c685c4ba7ac31b0a7cc`.
[Fixture and decoder](../rsp.md#first-resident-retirement-and-two-loop-lengths)

## Resident RSP effect publication

RPE1 (#1516 parameter `0000002C`) passed all 1,640 visits on each of two
independent cold direct SC64 boots and on both selected emulator stacks.
The sampler releases HALT at `0x801a8150` and reads the selected word once
at `0x801a8284`. The marker remains at DMEM `0x170`. The ordinary and
delayed BREAK instructions occupy IMEM `0x544` and `0x584` respectively.

At the earliest DMEM aperture, +1…+18 Count after release, both boots
see the marker in all eight first-instruction, three-instruction and
delayed-BREAK visits per form. The six-instruction form and sham
always return the sentinel at that cut. The six-instruction form
bounds publication to +4…+22 Count across both boots. The earlier
markers are already visible at the first read.

| IRQ-enabled observation | Ordinary first-store worker, Count | Delayed-BREAK worker, Count |
| --- | ---: | ---: |
| HALT and BROKE | +5…+23 | +15…+43 |
| Raw MI.SP | +9…+24 | +15…+38 |

These are envelopes of the one-shot bounds, with widths of 13–18
Count for the ordinary worker and 21–28 for the delayed worker.
The independent STATUS and MI reads leave the order of those internal
events unresolved. At the 28-CPU-NOP cut, all eight phase-matched pairs
on each boot see the ordinary worker halted and broke and the delayed
worker still running. This holds with IRQ-on-BREAK on and off. Raw
MI.SP distinguishes the workers when enabled, and remains clear when
disabled. The matched cuts agree on the recorded RI bank.

The selected Mupen stack exposes all four marker-writing forms and
both BREAK timings at its earliest taps. Its delayed raw MI.SP is
asserted by +4 Count, at least 11–12 Count before the console lower
bounds in the matched phase cohorts. Selected ares reproduces the
28-NOP STATUS and MI states. It sees the sentinel in all eight
quick three-instruction DMEM visits, with a +1…+14 Count aperture.

The RFR1, RVP1 and RVI1 control images retain their original measured
instructions and expectations. The RPE1 mailbox ROM SHA-256 is
`ee6a7d317e6340af42da4a7d860363c3f6a3568a0925894652df3a5fec0029be`.
The lock is `68a23b71561657daa981f19cd2dfdbea61e06e869eaa0dbe80ce4f56cebbfbc0`.
Raw packets and signed comparisons are archived under integrated ROM
SHA-256 `cdd7d181a0e5c93d8c7b2bac50a48491ccf219b19eac3832341c6e71e0886685`.
[Fixture and decoder](../rsp.md#resident-rsp-effect-publication)

## CPU-forced HALT and branch restart

HFP1 (#1516 parameter `00000030`) completed all 1,408 visits on each
of two direct cold SummerCart64 boots and on the selected ares and
Mupen stacks. All four packets match the reciprocal schedule. Each
emulator's corresponding visits intersect both consoles' measured
release and stop apertures and, for the register observers, the
post-HALT read apertures. The compared RI snapshots agree.

On each console boot, the release-through-set-HALT brackets span
+1…+12 Count. The quick SP observer brackets span +2…+18 Count
after set-HALT, and the later ones span +6…+20. All 480 forced
STATUS visits see HALT and all 32 natural BREAK STATUS visits
still see the worker running. The fresh MI.SP and ACK checks
pass after natural BREAK. The forced PC tap always agrees with
its own settled PC. The STATUS tap bounds the visible state at
read time and leaves the internal stop edge and the earlier
still-running window unresolved.

| Worker | Console PC taps per boot | Console completed markers, separate visits |
| --- | --- | ---: |
| Branch entry | 116 branch, 44 delay slot | 2…4 |
| Direct delay-slot entry | 116 branch, 44 delay slot | 2…4 |
| Branch-free | 160 linear | 3…6 |

The rewritten restart PC selects the pending-target route in 34
of 128 marker visits for each branched entry form. The other 94
take the linear redirect. Both emulator stacks always sample a
branch with branch entry and a delay slot with direct delay-slot
entry. Selected ares records zero retired markers in all three
forms. Selected Mupen records 16 for branch entry and branch-free
and 15 for direct delay-slot entry. Its direct-entry marker visits
all take the pending-target restart route at a later branch pair.
The raw PC, retirement and restart witnesses retain those distinctions.

The older independent restart packet has 21 branch and 11 delay-slot
stops. The original data and importer are retained under `historical/`
in the archive. The HFP1 cold mailbox ROM SHA-256 is
`230c54900ca04e35f5d0d38fe45c9088e4b952caab6e1c09e6dd56ac24c2cd10`.
The reference lock is
`f52cfb103d199e687c01e14807cc2120727d845b473a420e84bd69dc5fe9ae50`.
Raw packets and signed apertures are archived under integrated ROM
SHA-256 `e3c4eeb7e2956d40de2ca0128146681ff13f5be82d107a223c1883c4f271d4ca`.
[Fixture and decoder](../rsp.md#cpu-forced-halt-and-branch-restart)

## RCI1 resident COP2 issue and redirects

The `00000034` scope of #1516 passed all 176 reciprocal kernel groups and
16 independent early DMA BUSY visits on each of two direct NTSC
SummerCart64 cold boots with Expansion Pak. The cold mailbox ROM is
`8d95c2568ec43df5d2ba33b1346b7e7d41f3e10007a0bba3046ad2d2335fe5e7`.
Both boots retained the expected scalar and vector data, DMEM guards,
final BREAK PC, DMA cursors and payload, and IRQ acknowledgement. Each
clock below is a signed CP0 Count interval over 512 loop iterations with
intersecting release apertures inside each boot and visit order.

| Operation | Instruction slots | Hardware signed Count |
|---|---|---|
| MFC2 or CFC2 dependent minus independent | 0 / 1 | +1513…+1559 / +746…+791 |
| MFC2 or CFC2 dependent minus independent | 2 / 3 | −24…+24 for each |
| MTC2 dependent minus independent | 0 / 1 / 2 / 3 | +2281…+2326 / +2283…+2326 / +1514…+1559 / +745…+791 |
| CTC2 VCC consumer minus VCO control | 0 through 3 | −24…+24 |
| LW before and SW after any COP2 move, versus register sham | distance 2 | +746…+791 |
| LW before and SW after any COP2 move, versus register sham | distance 1 or 3 | −24…+24 |
| Taken BGTZ, J or JR minus taken BNE | parked or live offer | −22…+22 |
| One disjoint 320-byte read minus parked | all redirects | −22…+22 |

The early STATUS visits put BUSY at release +100…114 Count in all
eight live arms per boot and clear in all eight parked arms. The
redirect loop ends at release +7307…7329 Count on both boots. The packet bounds
the early DMA overlap separately. MTC2 retains a contrast at the
third programmed filler. The slot count describes the installed
instructions. The guest clocks the loop as a whole. [SGI RSP Programmer’s Guide, p. 43](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=43)

Both selected references under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
pass every functional group and early BUSY witness on the identical
ROM. Ares reproduces the timing pattern, including the distance-two
effect in both memory directions. Mupen reproduces the MTC2 contrast.
Its scalar and structural contrasts remain within ±22 Count, and its
BGTZ/J/JR redirects run 360…408 Count ahead of taken BNE when parked and
368…415 Count ahead with the DMA offer. The physical intervals span
zero at those redirect comparisons.

The first scout exposed misencoded additive offsets in the worker's
LQV/SQV instruction words. The second exposed a memory guard sharing
the last word of the zero vector seed. The corrected ROM encodes the
intended offsets and places both memory guard regions beyond the seed.
The retained RVI1 worker and RVD1 CPU sampler templates match the
parent byte for byte and use their original installed addresses.
On the selected Ares stack, the prior and candidate ROMs have
intersecting timing windows at all 96 RVI1 and 128 RVD1 edges.

Cold Default and warm ALL each reported 1,318 rows and preserved
every verdict of the qualified parent. The final ROM comparison
verified the same loaded segments, overlays and fixed PI payload
placement, with only the displayed revision changing.

## SEM1 SP semaphore across CPU and RSP

The `00000038` scope of #1516 passed all 22 ordered visits on two
independent direct-boots on NTSC SummerCart64 hardware. The configured
ROM SHA-256 is
`efde33e27d40f0c5052924e292928072be2263bb034bf0aa5baa34128a3212f8`.
The CPU and the RSP each read `0,1` following an explicit CPU clear.
Both split-reader orders also return `0,1`. An RSP `MFC0 $0,$7`
followed by either an adjacent RSP read or a CPU read after BREAK
leaves the observed read at `1`. This is the hardware read-and-set
side effect reaching either reader. [SGI RSP Programmer’s Guide, p. 88](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=88)

CPU MMIO and RSP MTC0 writes of either zero or one give `0,1`
on both readers, from both the clear and held starting states.
The tested nonzero value is `1`. Its first return is recorded as an
observation. The program checks the second return, completion PC,
SP DMA register snapshots, DMEM guards and the final clear.
No visit issues SP DMA or spins on the semaphore.

The selected Ares packet is byte-identical to both cold packets under
reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Selected Mupen with paraLLEl-RSP completes all 22 visits with intact
transport and cleanup. Its 12 discrepancies all involve an RSP
read failing to set the latch. CPU-to-RSP still returns `0,1`,
while RSP-to-CPU and RSP-to-RSP return `0,0`. The first read after
an RSP read to r0 is also `0` on either agent. Both writers produce
the measured `0,1` sequence on the CPU reader.

The existing RCI1 scope was replayed on the same Ares build after
adding SEM1. All 176 launch and deadline brackets still intersect
their original counterparts, with identical worker output and DMA
payload hashes.

Cold Default and warm ALL each reported 1,318 rows and preserved
every verdict of the qualified parent. The final ROM comparison
verified equal loaded segments, overlays and fixed PI payload
placement apart from the displayed revision.

## SVW1 posted stores and SP semaphore visibility

Both [#1516 reciprocal scopes](../rsp.md#svw1-posted-stores-and-sp-semaphore-visibility)
pass 1,216 visits on independent original NTSC SummerCart64 direct boots.
Each boot records 608 two-reader visits, with exactly one zero return
in each. The preserved RVP1 release store and Count stamps at
`0x801a8150` use the observed empty-window VI transition and two
release sleds. The launch brackets span 1–2 Count. The sampler
keeps the CPU semaphore read at `0x801a863c` and the first RSP
observation slot at IMEM `0x838`.

| CPU offers | CPU adjacent-opening to return, clocks | First CPU win, semaphore-first, RSP delay slots | First new marker, semaphore-first, RSP delay slots |
| --- | --- | --- | --- |
| None | 35–36 | 89 / 90 | Always old |
| One | 40–41 | 93 / 93 | 90 / 90 |
| Two | 50–51 | 99 / 100 | 96 / 97 |
| Four adjacent | 69–70 | 112 / 112 | 109 / 109 |
| Four spaced | 35–36 | 89 / 90 | 65 / 65 |

The pairs are kept by programmed release sled. There are 11
posted-store visits with CPU win and the old marker across the
two boots, all with the marker LW first. A pre-semaphore marker
LW advances the CPU-win cut by two slots versus a semaphore-only
replay at the same slot for one, two and four adjacent stores.
The two-post marker-first row at delay 97 on the second sled
returns old on one boot and new on the other, with a CPU win
and overlapping launch brackets on both. Semaphore-first
CPU-win cuts all see the new marker for posted stores. These
observations bound endpoint visibility and leave CPU issue and
peripheral admission unresolved.

SEM1, RVP1, the original SWP1 scope and the SWR1 compact
Default dispatch pass their existing checks. Current pinned
ares a734 and Mupen m735 each pass all SEM1 and SVW1
functional checks. Against the 1,216 forward console cells
they differ on 12 and 112 winner classifications and on 138
and 274 marker states, respectively. The older a649 and m648
SWP1 timing mismatches reproduce from their archived packets.

The addressed request SHA-256 is
`a370bafe36a777b73dbd76cfd0e3606b2d027a08662953a2764b322f5177d1ee`.
[Exact ROMs, raw packets and endpoint comparisons](</Volumes/TAS-Mini External/Accu64Validation/runs/sysad-sp-read-visibility-window-a370bafe36a7-scoped/README.md>)

## SYE1 SP yield across ERET and Status unmask

[SYE1](../rsp.md#sp-yield-across-cpu-exception-return) passes
all 38 visits on each of two independent NTSC direct
SummerCart64 cold boots with an Expansion Pak and the
standard four-port receiver. The addressed request SHA-256
is `c9b1174b6747cdbea9e199dc91e4878a364cc6b41ffee989ceaaaa2621591008`.
The scope ROM SHA-256 is
`3169bc130b9a509558b46ee16d52c39ed3e48aa068426422efc3c8d387e59b4a`.
The raw packets are
`ad78ff733de85021b63ab08f8ae6ab2854bbe1a6913919e65f43bec9efed7b6a`
and `acd5af87cb546096fb23f783135a8b9a33fe0ea8f27193068fbc44ec660d4afe`.

All 28 SIG0 visits per boot retire 192 worker additions
including both raw observers, with matching yield result
and payload controls. The DMA arm samples BUSY at the
pre-SIG0 status read and verifies all 320 bytes after the
worker stops. Each live SIG0 visit has overlapping release
and offer brackets with both of its same-order raw observers.

| NOP slots before ERET | SP vector Count minus first return Count, dry | SP vector Count minus first return Count, DMA |
| ---: | ---: | ---: |
| 0 | +20…+31 | +21…+22 |
| 16 | +12…+22 | +12…+23 |
| 48 | +5…+6 | +5…+7 |
| 128 | −33 | −33 |
| 192 | −33 | −33 |

The 48-slot visitors retire four to six markers before
taking SP. At 128 and 192 slots the saved EPC is the first
return instruction. The dry shortest-arm raw MI assertion
lies inside +8…+26 Count from the SIG0 bracket and the
DMA observations reach +36. At 48 slots all four dry
raw MI.SP brackets end before the live pre-ERET Count
stamp. Three of four DMA raw MI.SP brackets also end
before the stamp and one overlaps it. The HALT brackets
overlap that stamp in both treatments.

With MI.SP already pending, both boots enter at
`0x801a6244`, the second marker after `MTC0 Status` at
`0x801a623c`. Cause.BD is clear and the first marker bit
has retired. Both selected reference engines enter at
`0x801a6240`, with BD clear and zero retired markers.
The early-unmask visitors retire all eight markers before
SP on both boots. The dry unmask visitors take no SP
exception.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both engines pass all 38 functional visits. Ares with
the verified extended packet frontend passes the guest
endpoint timing checks. It moves SP before the first
return instruction at all 48-slot cuts. Mupen does so
at every live cut and misses the shortest-arm bound
by 19 Count. In the shortest arms hardware issues SIG0
41–46 Count from VI entry, compared with 44–46 in ares
and 24–26 in Mupen. Mupen yields after 168 additions throughout.
Ares yields after 168 or 192. The signed decoder preserves
same-work raw comparisons and the independent unmask result.
The installed worker matches YTK1 byte for byte.

The integrated ROM from `29a686f1`, SHA-256
`3fb831f476da8c956504db3315426cd634b9aea5bccf0f7a5d5c59a134af0013`,
passes 1,338 rows in cold Default and same-boot warm ALL,
with 263 expected skips and zero inherited verdict changes.
The host suite ran 166 tests with nine optional optical skips.

## PSO1 CPU posted writes before RSP SIG0

Two original NTSC SummerCart64 cold boots of #2487 pass all 132
visits and the in-ROM timing checks. The complete Default path
takes 96.174 ms from USB RUN to test end, and the warm
PSO1 → MPT1 (#2468) → PSO1 sequence passes all three rows.
The CPU code is copied
to `0x801a6000`, ends each posted train with the same SP_STATUS
store at `0x801a6428`, and opens the prefix 155 CPU clocks from
the release stamp. The RSP observer begins at IMEM `0x080` and
stores the 128 STATUS replies beginning at DMEM `0x100`. The eight
candidate RDRAM store addresses are `0x1b1000` through `0x1b1070`
at intervals of 16 bytes. Phase labels cover both CPU Count halves
and all six launch residues before SP release.

The all-NOP prefix takes 10 CPU clocks including the final store and
first post-store stamp. It first sees SIG0 at zero-based RSP sample
26 on both boots. The no-signal visits stay clear and the already-set
visits see SIG0 in every sample. All initial, terminal, RDRAM and
DMEM guards pass.

| Prefix | CPU issue minus NOP, clocks | First SIG0 minus NOP, RSP samples |
| --- | ---: | ---: |
| Two VI writes | 0 | +3…+4 |
| Four VI writes | +1…+2 | +7 |
| Eight VI writes | +39…+40 | +13 |
| Two RDRAM writes | 0 | +7 |
| Four RDRAM writes | +1…+2 | +12 |
| Eight RDRAM writes | +71…+137 | +22…+33 |
| Four VI, then four RDRAM | +39…+40 | +18…+31 |
| Four RDRAM, then four VI | +71…+149 | +18…+31 |

Two preceding stores can move the RSP's first observation even when
the CPU closes the issue bracket at the same time. This observation
comes from the RSP's own STATUS reads with no CPU readback to order
the write. The matrix retains both launch brackets, the complete
sample sequence, and the RI state on each side of the timed window.
The RSP sample stream quantizes visibility and leaves the exact
peripheral commit cycle open.

RAM-first minus VI-first adds +31…+108 CPU clocks on cold A and
+31…+109 on cold B. The first SIG0 sample contrast spans −13…+13
on A and 0…+13 on B. The slower RAM visits are preserved separately.
The grade bounds the stable VI issue contrast and allows a sample of
uncertainty around the four- and eight-VI visibility edges. It checks
the two-RAM issue span and uses lower bounds for the variable RAM
routes. Raw issue clocks and RSP sample indices remain separate
from the normalized timing result.

Both pinned emulators complete 132/132 visits and pass the functional
guards. Each shows zero RSP sample shift after the two-VI and
four-VI prefixes in the scored ROM. Their timing grades retain the
measured discrepancies. The native reference lock is
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.

The archive
`runs/9c9469712d9345b8b804bbc162005cb88be637d8179faad98a48d23e1b32775d`
contains the exact ROM, decoder, raw packets, signed contrasts, and
addressed handoff revision
`fd809cc8843a925f28ecca5f7749ab5369bb540f9c23ff5a8cd36d1993e5ff51`.
