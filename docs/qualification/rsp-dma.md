# RSP DMA qualification

[Qualification overview](../qualification.md) · [Test documentation](../rsp.md)

## SAR1 active SP write address retention

Two cold NTSC SummerCart64 boots passed all eight visits each, with
opposite traversal orders. Both used four neutral controllers and
the same EEPROM seed. The compact, spread, late-length and drained
visits all copied the tagged 16-byte successor from DMEM `0f00` to
RDRAM `1ea600` with the primary payload, the full RDRAM guard and
all of DMEM intact. The existing #1425 drained reload and #1426
queued rewrite holdouts passed all 32 and 16 arms respectively.

Both public address registers advanced between each spread offer.
SP_STATUS was `005` before the successor length store and `00d`
after it. The public DRAM cursor after the offer was `1e9a80`
and MEM_ADDR was `0a80` or `0b00`, within the primary transfer.
When the two address writes happened during BUSY and the length store
waited until idle, SP_STATUS and the public DRAM/MEM pair immediately
before the length store were `001` and `1e9c00/0c00`. The same
staged second pair still supplied the successor data.

The spread length-store bracket was +268–269 Count on both boots.
The late-length bracket ranged from +391 to +429 relative to the
closing primary offer stamp. The ROM grades the sequence and each
cursor's range independently. These Count brackets are diagnostic.

On the same scoped ROM, Mupen 31418124 and 4214dcfd both copy the
expected payload. The former publishes `1ea600/0f00` early in both
late-length visits. The latter retains `1e9c00/0c00` through the
pre-length sample and passes all eight visits. Ares f362b5e5 also
copies the full payload but publishes MEM_ADDR `0f00` while FULL is
still set and DRAM_ADDR is still in the primary range in both spread
visits.

The physical and native packets, decoder, and the original boot export
comparison are in validation archive
`2602ddb318976ed09b76ec98229b66bb3463e1230fceaae1d0b5cd0ac470f577`.
[Fixture](../rsp.md#cpu-address-staging-during-an-active-sp-write)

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
[Fixture and decoder](../rsp.md#cached-halfword-publication-across-a-conflict)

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
[Fixture and decoder](../rsp.md#one-320-byte-refill-across-staged-cache-evictions)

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
[Fixture and decoder](../rsp.md#single-read-refill-apertures)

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

[Fixture and decoder](../rsp.md#staged-refill-with-clean-and-dirty-victim-placement).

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
[Fixture and decoder](../rsp.md#live-rsp-cursors-during-wrapping-imem-dma)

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
[Fixture and decoder](../rsp.md#staged-addresses-on-a-drained-rd_len-reload)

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

The DMT1 integration reproduced a #1462 PC mismatch on the cold Default
and warm ALL paths, then in two targeted visits on the same unmodified
ROM. Quiet self-HALT consistently reported `0x800` at the first HALT
sample, after the ACK write, and after DMA drain. The immediately
preceding instruction is MTC0 Set HALT at `0x7FC`. The corresponding
BREAK continued to report `0x7F8` at every stopped sample. The raw quiet
IRQ remained clear and the DMA, owner, and payload guards passed.
The quiet-arm check now covers the entry to the two-NOP landing pad
as well as the PC after either NOP. Stability through drain is still
required. The pre-change raw packet SHA-256 values are
`4ac08c41d8d0577d9b3c4f011a0d0f8dd6d90b079e2ef8612dbd2c46dcd5ec0d`
and `afa02164cca5d74410275e739eb29b6f409a5fa8ece8e331d21947bba60d7434`.
[DMT1 qualification](cpu.md#dmt1-d-cache-maintenance-timing)

Pinned ares passed all groups on the exact ROM. Pinned
Mupen64Plus delivered and cleared both IRQs as expected and
passed the owner, opcode and payload checks. It reached
the queued transfer's terminal cursor before the first IRQ
sample, with STATUS `4FC0` at that sample. It failed the
separate DMA residency and cursor checks in both arms.

[Fixture and decoder](../rsp.md#running-sp-interrupt-and-break-during-queued-dma)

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
[Fixture and decoder](../rsp.md#deferred-consumer-ordering)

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

## Fixed-address SP DMA row geometry

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`f7dbcab9cc7cf65dd8710dcb5f049c01f767cd284dc9d4604cbdfdb51e091199`
built with libdragon `e356bf3f56f7`. Both passed all 64 functional
and timing trials. The input and the 2 KiB-aligned source at
`022000`, IMEM start `1000`, and queued DMEM `0000` → RDRAM
`021008` match the address-rewrite fixture's DMEM control.
[Fixture and decoder](../rsp.md#fixed-address-timing-across-incoming-imem-row-geometries)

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

### Integrated #1440 timing band

The integrated DMA row-geometry test uses a 2,380–2,700 Count
overlap band for the 256×8 STATUS-and-Cause sampler. On unchanged
`c3c8e2a`, two direct SummerCart64 cold boots with Expansion Pak
reproduced a visit with a 2,385–2,417 Count bracket. Two additional
targeted repeats on the second boot ended at 2,416 and 2,417 Count.
Every repeat passed the FIFO, payload and ACK checks and the
1,950–2,400 Count contrast against one 2,048-byte row. The standalone
packet check retains its 2,425–2,700 Count band.

### Matched STATUS sampling cadence

A single direct-boot diagnostic ROM ran the integrated observer with
the source at `222000` and `1A2000`, in different RDRAM devices at the
same low 19 address bits. Both addresses reproduced a 256×8 STATUS
arm that began its terminal IRQ bracket at 2,380 Count, with BUSY
clear bracketed from 2,345 Count. The earlier IRQ could therefore
track earlier DMA completion, and changing the device alone did not
remove it.

On the same ROM, giving both observers a fixed Cause sample schedule
and placing the optional STATUS read ahead of that sample changed the
completion timing. At `222000`, all fixed-cadence STATUS brackets
lay in 2,413–2,482 Count across two sweeps, compared with 2,380–2,576
Count with the original free-running loop. The RSP's BUSY poll
counts also changed, providing an independent witness that the
observer cadence affects the transfer. The exact contribution of
the standalone launch and original buffer placement remains open.

Version 2 uses the fixed cadence and retains the integrated overlap
bands and the matched one-row contrast. The STATUS reads remain a
separate active observer, with Cause-only as their control.

## SOC1 packed SP row observer cadence

Two direct SummerCart64 NTSC Expansion Pak boots passed all 192
visits each at raw Count launch phases 2 and 4. The 928 signed
comparisons have intersecting release brackets. The realized tap
starts were +2…+4, +5…+7 and +8…+10 Count from their nominal
64-Count slot, and paired Cause starts differed by at most two
Count. The opening and closing RI samples both read `007f3634`
on every scored visit.

| Destination and poll-loop padding | Sham polls | SP_STATUS or SP_DRAM_ADDR minus sham | MI_INTR minus sham |
| --- | ---: | ---: | ---: |
| DMEM, zero | 131 | +1 | 0 |
| DMEM, four | 90 | +1…+2 | 0 |
| IMEM, zero | 126 | +2…+3 | 0 |
| IMEM, four | 86 | +2 | 0 |

In padded DMEM at the +3 programmed offset, both SP reads add two
polls in raw phase 2 and one in raw phase 4. The other offsets add
one in both phases. The first relative-phase grade selected different
raw phases across boots and exposed the extra poll. The final ROM
fixes the launch residues and grades the bounded positive
SP-read contrast.

Padded IMEM raised IP2 at Cause sample 14 in the sham and MI_INTR
visits and sample 15 in the two SP-read visits. Their IRQ brackets
overlap. All 192 matched SP-read-minus-sham IRQ intervals include
zero, while their RSP poll differences are positive. This isolates
an SP observer effect that occurs in both local banks and depends
on the resident worker's poll spacing.

The unselected ROM ran the full Default matrix in 147.869 ms from
USB dispatch to test end. The warm #2537, #1440, #2537 sequence also
passed, with SOC1 taking 147.766 and 159.975 ms. The archived #2534
ROM repeated its compact timing match in 143.186 ms.

Installed ares `ffa62d2b` completes all payload and terminal checks.
It gives 119 and 83 IMEM polls for the two spacings across all
observers, with zero SP-read-minus-sham difference. Its DMEM IRQ
ends by +202 Count. Installed Mupen `2dee284a` copies the payloads
and preserves settled registers. It reports one RSP poll and
asserted IP2 at the first Cause sample.

The scope ROM, reciprocal capture, raw checkpoints, and exact native
lock are in `Accu64Validation/runs/cc43a0256ed5bbf1cf463958c039e541641bdb4d23416ee3880d78802c2ef20f/`.
The addressed request SHA-256 is
`30d7c7fa0dd378d53fb7a039a08a200c2e8a272cf3b75519be91ff4160347b66`.

## IFL1 RSP issue during packed reads

Both direct SummerCart64 NTSC Expansion Pak boots passed all 256
visits at raw Count phases 2 and 4, reversing the initial visit order.
The 1,280 signed comparisons have intersecting RI-relative release
brackets. Every closing and opening RI witness was `007f3634`.
Across 256 matched shifts from PC `0x100` to `0x104`, every RSP BUSY
poll count was identical.

| Scalar slots before subsequent polls | 8-byte DMEM | 8-byte IMEM | 16-byte DMEM | 16-byte IMEM |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 131 | 126 | 131 | 115 |
| 1 | 118 | 111 | 118 | 99 |
| 2 | 98 | 98 | 98 | 98 |
| 3 | 98 | 98 | 98 | 98 |
| 4 | 90 | 86 | 90 | 79 |
| 5 | 85 | 79 | 85 | 74 |

Moving two independent counter updates ahead of the dependent branch
adds 29 polls in DMEM at either row width, 26 in eight-byte IMEM,
and 27 in sixteen-byte IMEM. The late and early schedules execute
the same instruction counts. All measured signed IRQ intervals
overlap zero, including the dependency-schedule, slide, and bank
comparisons. The poll-count difference depends on the local bank
and instruction schedule. The fetch width and the individual
delivery and branch delays remain unresolved.

The 160-visit Default profile passed in 151.054 ms from USB dispatch
to test end. SOC1 on the same ROM passed in 147.783 ms. The warm
#2539, #2537, #2539 sequence also passed, with IFL1 taking 150.629
and 158.976 ms. The paired full profiles retain the remaining
sixteen-byte layouts and their dependency-schedule controls.

Installed ares `ffa62d2b` and Mupen `2dee284a` preserve all
payloads and settled registers. Ares gives 97 and 89 IMEM polls
at eight-byte padding two and three, where both console banks
give 98 at both spacings. Mupen sees asserted IP2 at the first
Cause sample and reports one poll in each visit. Both retain
zero poll-count shift under the four-byte relocation.

The scored ROM, reciprocal capture, raw comparisons, dependency
and native lock are in
`Accu64Validation/runs/3dc6fc36c249ce33b30a4deaa06a6a81b3c3b37ac92614115f759c4398e8ae2a/`.
The addressed request SHA-256 is
`ed2ac0fc5e123c9ca688a37ec03a8f210cb87b77607edab2120c041a5753d068`.

## FWR1 fixed-work register turn

Both direct SummerCart64 NTSC Expansion Pak boots passed all 864
visits with reciprocal orders. The RSP completed exactly 64
iterations at every opening. All 576 live visits per boot still had
DMA_BUSY at the final RSP read before BREAK and at the separate CPU
STATUS witness after the IRQ. Payloads, guards, settled cursors and
IRQ acknowledgement passed. All 5,376 signed comparisons had
intersecting release brackets, with RI `007f3634` before and after
each visit. The release-to-Cause aperture was nine Count wide.

| Destination | Row width (bytes) | Register-loop padding | Register minus scalar (Count) | Same contrast minus dry (Count) |
| --- | ---: | ---: | ---: | ---: |
| DMEM | 8 or 16 | 2 | +30 to +61 | +14 to +70 |
| DMEM | 8 or 16 | 3 | −9 to +16 | −25 to +25 |
| IMEM | 8 | 2 | −9 to +16 | −25 to +25 |
| IMEM | 8 | 3 | −16 to +15 | −31 to +24 |
| IMEM | 16 | 2 | −16 to +15 | −32 to +18 |
| IMEM | 16 | 3 | −107 to −76 | −116 to −67 |

Both registers give the same bands. The dry register-minus-scalar
bands include zero across both cadences. At two slots the DMEM
scalar live-minus-dry bands also include zero, so the additional
elapsed time follows the register-read treatment at that cadence.
At sixteen-byte IMEM and three slots, DMA adds 88 to 107 Count to
the scalar loop while the register loops overlap their dry controls.
The Cause brackets resolve elapsed fixed work and leave the
individual register and instruction service clocks open.

The 144-visit compact Default profile passed in 138.685 ms from
USB dispatch to test end. A warm sequence of #2540, #2537, #2539
and #2540 passed in 139.093, 147.814, 151.576 and 140.243 ms.
The host suite ran 198 checks with ten optional skips.

Installed ares `ffa62d2b` and Mupen `2dee284a` complete all 864
visits with correct payloads and settled registers. Both clear
BUSY before BREAK in all 288 live DMEM visits. Mupen also clears
BUSY in all 288 live IMEM visits. Both fail the guest grade.

The scoped ROMs and raw packets are in
`Accu64Validation/runs/457be43c763f069b2b3ef94ddd3d4ae38bbeb8c9cd69cd7b54367a8268bff6b0/`.
The addressed request SHA-256 is
`fe791197ee187d1b01e04b20af4eb192b0d3bc86cf502c3f7f3c1711bf130490`.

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
[Fixture and decoder](../rsp.md#cpu-owned-imem-primary-with-an-incoming-dmem-successor)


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

[Fixture and decoder](../rsp.md#incoming-sp-dma-addresses-while-full)


## Incoming SP DMA response without cache work

ROM `b2e80e548da54d01fd35b4c842d7c8b13fd2aee78e487c8f233b36d06ed903c1`
passed 672 response arms on each of two cold direct SummerCart64 NTSC
boots with Expansion Pak and four neutral ports. Each boot used
5.030 seconds powered off. Both boots also passed the 420-arm original
`RUN 1468 rsp` indexed-writeback profile.

The producer offers a single incoming row at RSP PC `018`, with
physical RDRAM `1E0000` and local `0380`. At gap zero, BUSY is
set and the independent observers still read the drained primer's
`0448/1E0088/FF8`. At gaps one through three the cursors read the
staged addresses and RD_LEN reports `000/008/028` for the 8-, 16-
and 48-byte requests. All 96 active BUSY samples from zero through
12 intervening instructions return one. The no-DMA visits keep
the primer cursor, length and destination guard.

Terminal cursor and LEN values first appear at gap four. Individual
later visits still read staged values, including RD_LEN `008` at
gap six for the 16-byte row and local `0380` at gap 32 for the
48-byte row. The independent data reads retain the guard through
gap 12 and see the first copied word at gap 16. The observer
alternatives preserve separate samples and terminal payloads.

With the RSP halted, CPU-offered 8- and 48-byte rows report BUSY on
the immediate visit and clear on the 32-slot visit. The outer
offer-to-BUSY-read intervals span 1–17 and 17–31 Count. Cursor,
LEN, copied data and raw MI.SP are separate observations.

The response packet SHA-256s are
`58a2c99d77e0ed5f0662036c9d9145e336740e19c434eddab7988bd0a5295064` and
`9a10d54f5a46681e1c710345cee3aeb73468714f15999e0f47980f472eae6e65`.
Raw packets, prior calibration visits, exact ROM and ELF and
signed CPU brackets are in
`Accu64Validation/runs/b2e80e548da54d01fd35b4c842d7c8b13fd2aee78e487c8f233b36d06ed903c1/`.

The separately rebuilt exact-main ROM from `2765f1b` matches the
archived cold baseline bit for bit. The candidate cold suite, both
warm `ALL` batches and the first two shuffles agree with all 1,047
baseline outcomes. The final repeated shuffle reports #1144 mask
`0800`. In that trial the immediate post-END sample retained old
CURRENT `270310` with DMA_BUSY clear. The held sample reached
`270318` and raw MI.DP asserted after thaw. This snapshot shape
also appears in earlier qualification. A targeted exact-main
boot and 19 same-boot reruns pass #1144. That ROM left the full
repeatability gate open.

The candidate rebased onto `c76ac31` with a numeric response
selector in the memory-map parser stalled after the startup
banner. A control restored the parser and resident
code addresses from `c76ac31`. It matched all 1,049 cold and warm verdicts and
passed all 672 response arms. The response probe now runs as
on-demand ID 1508 in a dedicated overlay. Its DMA source and
primer use fixed scratch addresses, and the ROM scores the
offer and sample Count brackets.

On original NTSC hardware with an Expansion Pak, direct
SummerCart64 boot, four neutral ports and 5.030 seconds powered
off, ROM
`6beba25f96f50a5b6d82196bd57fcb850f3ef8821c62564860c1edfb5f6deeb0`
matched all 1,049 existing outcomes on cold startup, two warm
`ALL` batches, and `SHUFFLE 1`, `SHUFFLE 3735928559`, and
`SHUFFLE 1`. A final warm `ALL` after targeted runs matched
again. All seven full reports carried the expected on-demand
skip for #1508 and all nine #381 yield-tail observations, with
zero unexpected skips.

`RUN 1508` passed all 672 arms. Its RAW packet SHA-256 is
`cebece708a775382b40155999ebf8ebd7f39d1d12597d69641e35ff974ba9eb5`.
The existing #1468 `rsp`, `paired` and plain selections passed
420, 96 and 1,296 arms, respectively. #1506 passed 192 arms.
The raw packets, complete transcripts, exact ROMs and
per-generation comparisons are in
`Accu64Validation/runs/6beba25f96f50a5b6d82196bd57fcb850f3ef8821c62564860c1edfb5f6deeb0/`.

[Fixture and decoder](../rsp.md#incoming-sp-dma-response-without-cache-work)

### Rebase onto `4e3e613`

The `4e3e613` baseline and `1047eaa` candidate ran on an original NTSC
N64 with an Expansion Pak, direct SummerCart64 boot, four neutral
controller ports and 5.025 seconds powered off. A USB capture lost part
of the first baseline cold report. The comparison uses a complete cold
report from a separate boot of the same ROM and the complete warm
report from the first boot.

The candidate cold suite, warm `ALL`, and warm `ALL` after `RUN 1508`
matched all 1,050 existing outcomes. Each default report logged the
expected on-demand skip for #1508 and all nine #381 yield-tail records.
There were zero unexpected skips or other regression flags. `RUN 1508`
matched in the ROM, and the packet decoder verified all 672 arms with
zero errors.

The #1508 packet SHA-256 was
`e7e0cdadb736541d22f16dc6812005768bd71c6327c4c3e778ca00a8634b292e`.
The baseline and candidate ROMs, USB captures and per-ID comparisons
are archived in
`Accu64Validation/runs/508d661e09f454af860debfda9414575cf654f98d81535f5683114afd2076a11/`.

## Paired address-write spacing

Exact ROM `2f0ae3601f8f3a69c1bb63befa062433c6fc12268a28ef7c4eb01533aecdcf4a`
displays `0dfff5a` and includes `fbeb221` with libdragon `e356bf3f56f7`. The paired profile
ran on independent direct SummerCart64 cold boots of the original
NTSC N64 with an Expansion Pak and four neutral controllers. Each
lease used the same 4 Kbit EEPROM seed and about 31 seconds powered off.

On the gap-zero tap, both VI states and both visit orders returned
BUSY one. Adjacent writes returned DRAM_ADDR `1E0000` and RD_LEN
`000`. With 269 intervening instructions, the same observer PCs
returned the drained primer `1E0088/FF8`. Both schedules returned
`1E0000/000` at gaps one through three and `1E0008/FF8` at gap
four, still BUSY. The local word retained its guard at gap 12.
At gap 16 it was old with live blank VI and copied with VI disabled.
All gap-24 words were copied. Terminal cursors, guards and SP
interrupt acknowledgments passed independently.

All 76 adjacent/spaced release brackets intersected on each boot. The
release intervals span +162…+166 Count from the stopped-VI anchor
and +162…+197 Count from the live half-line bracket. The RSP
tap positions are executed-instruction slots after RD_LEN.

The exact selected ares `f035248` and Mupen64Plus `72bcdafc` stacks
under lock `d689a213eab573c0da41e1e88065dbcec6d59cb06f7f96eb4a7925282f7bd8bb`
each pass 44 of 152 arms. Both expose terminal cursors and clear
BUSY for both gap-zero schedules. The detached ares two-deadline
option with the same lock passes 144 of 152 arms. It returns the
staged state for both gap-zero schedules. Its four live-blank gap-16
words are already copied, a raw difference inside the accepted
data-transition aperture. The option-off packet is byte-identical
to the selected ares packet.

The legacy RSP program and both CPU measurement routes retain the
same 3,760 bytes at `0x80080030–0x80080EDF` as main. An early relink
moved the legacy wait loop and saw one late local-data miss. The
final overlay keeps that loop in place. A later scout opened one
paired release at +183 Count because it preloaded code after the
anchor. The final profile preloads the release lines before
sampling its anchor and retains the original +160 deadline.

The physical packets have SHA-256
`4bc19ea5efc531144fd78878061ce5ccb1d88d3c812dd2a86643e424ba013417` and
`56068eab2cefbc685695e55e5ccdf209e04baa7342d3fab9aa17bd953fdb40f5`.
The exact ROM, packets, signed brackets, native build receipts and
layout checks are in
`Accu64Validation/runs/2f0ae3601f8f3a69c1bb63befa062433c6fc12268a28ef7c4eb01533aecdcf4a/`.

[Fixture and decoder](../rsp.md#paired-address-write-spacing)

## Intermediate address-write spacing

The qualified ROM `8a80507243a7797c28aad7b4705ead8f2ba18439c53396ab12ba8cd0bb48531f`
displays `1371c5c` and uses libdragon `e356bf3f56f7`. The NTSC N64
used an Expansion Pak, direct SummerCart64 cold boot, a dedicated
4 Kbit EEPROM seed and four neutral ports at the 900-cycle setting.

Both cold scouts and the scored cold scope returned BUSY one at both
RSP taps in each schedule and VI mode. The first DRAM_ADDR and RD_LEN
taps returned `1E0000/000` for adjacent writes and `1E0088/FF8` with
1, 2, 4 or 269 intervening instructions. The second tap returned
`1E0000/000` throughout. Thus one inserted NOP reaches the prior-register
outcome observed with the long gap, for this descriptor and launch.

In the scored cold packet, all ten disabled-VI taps at slot 16 returned
the copied word `76A92D10`. All ten live-blank taps at the same slot
still returned the old word `A2DF90C4`. The live-blank words stayed old
through slot 18 and all slot-24 reads returned the copied word. The two
scouts had both values at disabled-VI slots 17 and 18 for the one-NOP
arm. A stricter scout also had an old slot-18 word for the four-NOP arm
with the final cursors, payload and guards intact. The ROM retains the
observed transition at disabled-VI slots 17 and 18. Each tap comes from
its own release, and the Count aperture does not resolve a common
subcycle across those visits.

Both qualification boots passed all 280 arms. Their only sampled-word
difference was the disabled-VI slot-18 transition in the long-gap arm.
The first release brackets
span +162…+165 Count from the stopped-VI anchor and +162…+198 from the
live-blank half-line bracket. All 224 adjacent-versus-spaced bracket
pairs intersect. The original 1,376-byte RSP image and 96-byte CPU
release body match `main`. The unchanged legacy #1508 code starts at
`80080030`. The linker bounds the full overlay to a single 16 KiB CPU
instruction-cache index span. Build and archive checks verify the offer,
observer and BREAK PCs and the patchable NOPs.

The exact lock
`682ee47bed2d9e463396de5225e210a048b33f9012a9aee3aeb55d68116d79d4`
selects ares `7953c7d` and Mupen64Plus `798753aa` with paraLLEl-RSP
and Angrylion. Each passes 86/280. The detached ares prior-register
and live-blank delay options pass 238/280. They return the staged
registers on all eight first DRAM_ADDR and RD_LEN taps with one NOP.
They match those registers with two and four NOPs and the long gap.
The detached option publishes data early at slot 15 with VI disabled
and at slots 17 and 18 with live blank VI. The one-NOP live-blank
arm also publishes early at slot 16. All 280 release brackets
intersect the scored cold reference for each emulator packet.

The scoped cold and post-suite packet SHA-256 values are
`370e3d3bd3d9337281f0ce427885d162a58c1b50eb70c72f72a9509d4ff2c7fa` and
`690315c7ead5ea2fc2cb1de718b2fd2c708be17817b82e506b892002e3871deb`.
The exact ROMs, independent packets, signed brackets, build identities
and layout checks are in
`Accu64Validation/runs/8a80507243a7797c28aad7b4705ead8f2ba18439c53396ab12ba8cd0bb48531f/`.

[Fixture and decoder](../rsp.md#paired-address-write-spacing)

## Queued SP DMA address rewrites

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 ran standalone ROM
`70394b1ef6e39bc86db5e354f3ca4d9e871b3eaca0d664a5e3066338fb7fc2e8`
built with libdragon `e356bf3f56f7`. Each boot ran both bank
directions and all four rewrite modes twice, with reciprocal
visit order. [Fixture and decoder](../rsp.md#address-writes-while-an-outgoing-dma-waits-in-the-fifo)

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

## Wrapping IMEM DMA at paired refresh phases

ID 1045 passed sixteen trials in two independent cold NTSC N64
boots with an Expansion Pak, EverDrive-64 X7, four neutral
controllers and libdragon `e356bf3f56f7`. The exact ROM SHA-256 is
`7d242035603dcf405be7fc433b5e5c3ab6dad078d9b7f28895f32871bf6bb2be`.
[Fixture](../rsp.md#wrapping-imem-dma-at-paired-refresh-phases)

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

## Eight-byte DMEM write behind a maximal IMEM read

ID 1044 passed all 12 trials in two independent cold NTSC N64
boots of the scored cartridge. The console used an Expansion Pak,
EverDrive-64 X7 volatile USB upload, four neutral controllers and
libdragon `e356bf3f56f7`. The exact ROM SHA-256 is
`6a2a630ebff7f8ad5772ec44ef1270a0850a730c7f8f9e5397a35f5933bef675`.
[Fixture](../rsp.md#eight-byte-dmem-write-behind-a-maximal-imem-read)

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
[Fixture](../rsp.md#cpu-dmem-read-at-dma-ownership-rollover)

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

## CPU DMEM read during queued RSP DMA

ID 1040 passed all 96 trials on two cold NTSC N64 boots
and their dedicated USB reruns. The ROM SHA-256 is
`6a5346a7a68f7b803633f6bbc19690fe3082197eacf3be16c473adca30d48501`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Test #1038
also matched in the cold and targeted batches.
[Fixture](../rsp.md#cpu-dmem-read-during-queued-rsp-dma)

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

### Register-only queued DMEM observer

An RDO1 integration pass caught a 61-Count idle #1040 read in
the cold reverse visit at the +128 target. The actual read
opened at +177 and both STATUS taps showed BUSY and FULL
clear. The same visit on current main opened at +177 and
took 21 Count. Every other candidate verdict matched main.

The linked sampler wrote the first STATUS record to cached
memory before opening the DMEM bracket. Those stores could
allocate lines or evict dirty data during the observation.
The revised sampler holds the STATUS, DMEM and Cause values in
registers until after the closing STATUS Count. The dependent
DMEM load stays within the first half of a warmed 32-byte
instruction line. The raw packet and all existing timing and
state checks retain their original format and limits.

The cold suite retest covered all 24 #1040 visits. Idle loads
took 15–16 Count. Early single and chained loads took
127–128 Count and the late chained load took 74 Count. The warm
repeat recorded 15–16 Count idle, 127–128 Count early active and
74–92 Count late chained.
The old and new linked samplers, actual openings, full
transcripts and same-lease main controls are in the RDO1
archive under ROM SHA-256
`8cb839964248713ed8ce5bf5530ae7c7500507406b1b9f6d47f7c0e5cc6a2b77`.

### Queued local-port grant sweep

DLG1 (`RUN 1040 00000001`) completed all 644 visits and
passed the guest score on each of two cold direct SC64 boots.
The original #1040 worker and timed CPU path link at the
same addresses with the same machine code. The new scope
installs its independent cached issuer at `0x801a6000` and
uses the original RDRAM sources at `0x279000` and `0x27a000`.

| Cut | CPU openings from pre-release Count | Queued read width, Count | Queued minus no DMA, Count |
| --- | ---: | ---: | ---: |
| Initial primary | +23…87 | 178…280 | +162…264 |
| First successor handoff | +221…335 | 45…135 | +29…119 |
| Steady queue | +2,006…2,088 | 47…129 | +31…113 |

The table combines progress and untouched-guard reads.
All 120 queued pairs per boot open within two Count of
their respective no-DMA controls. Every post-read STATUS in
those visits shows BUSY and FULL. Steady progress still has
222–224 offers to enqueue. The early cursor visitor returns
primary source +128 in its +23…36 bracket, then +256 in the
next bracket. At the first handoff the independent cursor
moves from primary +1,920 to successor +128. Separate
payload loads return both the primary and the successor
pattern. The tagged visits return both alternating patterns
during the steady sweep. The payload values are bound by the
CPU load brackets, which include any local-port wait.

Pinned ares `717a92a` and Mupen both pass 644 functional
visits and fail timing. Ares exposes zero successors left
and clears BUSY and FULL before returning. Mupen returns
all corresponding queued loads in 16 Count. At openings
within two Count of the hardware visits, ares is
+12,384…12,427 Count late during the initial primary and
+10,499…10,615 late in the steady queue. Mupen is
−264…−162 and −113…−31 Count respectively. The untouched
guard carries the same class of physical stall as reads of
the worker's progress location. This supports a local-port
service boundary shared by the addresses.

The sealed descriptor-retirement build `b3bbcc3d` restores BUSY
and FULL after all 120 queued progress and guard reads. Its
steady samples take 18…59 Count with 216–217 offers left.
The physical controls have 222–224 offers left. The detached
owner-only replay gives the same DLG1 packet. Enabling its
optional 128-byte primary parcels moves the initial matched
duration from 52…95 Count early to 65…108 Count late. It
raises steady remaining offers to 219–221. The absolute
return and descriptor-progress observations remain separate.

The scoped ROM SHA-256 is
`0163c40ba2a6529d023515bb5009a2bdb3222d024ad53fe6137657f0a58e0951`.
The two physical packets, emulator receipts, signed comparisons,
layout check and exact ROM are archived under integrated ROM
SHA-256 `423fba352ff434999c8096843bcb178ef949af1ced4ef3a7d65369021275c51f`.
Both 1,205-row landing batches pass, including the unchanged
#1040 and the #1157, #1158 and #1163 chronology checks.
[Fixture and decoder](../rsp.md#cpu-local-port-grants-during-a-continuous-dma-train)

## RSP-side 512-byte DMA visibility

ID 1039 matched across 200 trials on two independent NTSC N64 cold
boots and their USB reruns. The exact ROM SHA-256 is
`9451553d9c6d5357b2144ce72153de5950cdef2ad89eef7425e090f72a71ff84`.
The captures used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
The #1038 controls also matched.
[Fixture](../rsp.md#rsp-side-512-byte-dma-visibility)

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

## Serial 512-byte SP DMA rounds

ID 1038 passed all 56 timed arms and their single-descriptor
probes on two cold NTSC N64 boots and two targeted USB runs.
Both requested controls use cartridge SHA-256
`4b99e856eecbd9d8304990d8e4c4a02186d497e14fd765009ca663008fc7c2fc`.
The captures used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers.
[Fixture](../rsp.md#serial-512-byte-sp-dma-rounds)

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

## Matched wrapping DMEM rows and source

ID 1037 matched on 2 independent cold NTSC N64 boots
and their targeted USB reruns, covering 64 trial arms and 192
signed pairs. The scored ROM SHA-256 is
`bb5c1727fb23295183a673faae458e0ec3fdd819e7d4710f32102c3822aed77a`.
Every boot used the pinned libdragon SDK `e356bf3f56f7`,
Expansion Pak, EverDrive-64 X7 and four neutral controllers.
[Fixture](../rsp.md#matched-dmem-descriptor-length-and-source-placement)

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

### First-checkpoint wrapping register prefixes

The [WRP1 scope](../rsp.md#first-checkpoint-register-prefixes)
passed all 324 visits on each of two independent NTSC SummerCart64
ROM-direct boots with an Expansion Pak. The selected ROM is
`a249ec7584875f773a1d95715580f1cc426f2bc60c2eaa61f1596a7fdcfc8eab`.
The raw packets are
`be29d9dbb1ff29108e82f4da484c9787fd23af25552e408bf70788e321d44a90`
and
`d7e967acf9e92be897a8ddc233df5820d25920cacd32d1b5159ec019ad2a8284`.
The ordinary #1037 matrix passed before and after a warm prefix
sweep. That sweep also passed.

The CPU word load is at `0x800900f0`, the checkpoint call at
`0x80090110`, and the original register observer starts at
`0x8008f41c` on both intake and qualification ROMs. A return cut
stamps before the result store. The original full arm includes those
stores. Clearing trace slots through the cached alias shortened the
scout's full intervals. The qualified path clears through the uncached
alias, and the full arm again includes the cost of allocating its
result lines. The mode's separate shift and residency controls retain
halfline 194 at the first checkpoint.

| SP source | Initial CPU access | Full train, Count | CPU words at first checkpoint | Shift in first SP cursor |
| --- | --- | ---: | ---: | ---: |
| `24F0E8` | Uncached | 344–345 | 108 | |
| `24F0E8` | Uncached, +96 Count | 334–335 | 111 | +640 bytes |
| `24F0E8` | Resident | 350–401 | 662–664 | |
| `3C0000` | Uncached | 452 | 129 | |
| `3C0000` | Uncached, +96 Count | 452 | 132 | +384 bytes |
| `3C0000` | Resident | 450–451 | 664 | |

On the same prefix ROM, ares `2b599791` takes 1,656–2,114 Count to
finish the register train from `3C0000`. In the unshifted uncached
arm the first large matched prefix difference is at SP_STATUS,
417–445 Count. The shifted and resident arms show their first
large difference at VI_CURRENT, before the first SP register read.
The resident VI prefix difference is 248–249 Count. Each return
stamp precedes its result store. These paired measurements place
some of the delay on a path shared with VI. The cause of the
archived 1,773–1,814 Count `24F0E8` Default delay remains unresolved.

### Hot SP register cadence under wrapping DMA

Two reciprocal direct SummerCart64 cold boots passed all 80 visits
each for #1037 parameters 2 and 3 on an original NTSC console with
the Expansion Pak. Both CPU opening halves were fixed to the same
DPC-relative release phase. The actual openings were +4096 and
+4097 Count. All 40 active/parked pairs per boot had common release
and beam apertures with their MI controls, and all 80 corresponding
visits overlapped across boots.

| Prefix, reads | SP parked | Added by active SP at `24F0E8` | Added by active SP at `3C0000` | MI parked | Added to MI |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 12–13 | 0–2 | 0–2 | 7–8 | 0 |
| 4 | 49–50 | 0–6 | 1–6 | 28–29 | 0 |
| 8 | 98–99 | 4–12 | 5–14 | 56–57 | 0 |
| 12 | 146–147 | 12–21 | 14–23 | 83–84 | 0 |

The added cost is measured per matched active/parked pair, in
CP0 Count. SP columns pool the four address and length registers.
Ares `2b599791` and Mupen `5c37f3e0` both complete all functional
visits on the same ROMs and add only 0–2 Count to the 12-read SP
train. Their parked SP spans are 134 and 158 Count, respectively.
Both fail the guest timing grade. The signed per-port results keep
the idle reply cost and the cost of live DMA separate.

WRP1's cold trace slots retain their independent checks. The
upper-source short cuts stayed observational after their VI,
STATUS, DRAM and DPC prefixes moved by 14–17 Count in development
even with the original PCs and overlapping opening brackets.
The complete `3C0000` train stayed within one Count. The nominal
complete trains and the reproducible `24F0E8` return prefixes
are checked separately from the hot-register scope.

A separate cold parameter 1 boot completed 324 visits. The warm
sequence passed parameter 1 and both hot profiles, with a passing
#1037 Default row before and after the three profiles. The warm ROM
was `8f685790993973ffcd80d0e04f2b7ed106e209c3ee82d29695d736502806b80f`.

| Cold scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Parameter 1 | `ce01a52eb228e83869c03af219124a3d3f661a4d711441e281571bf248c6c7fe` | `d668236492435f60b8ed665ca884040a8a98806c3b19f3e7b04f76af6e406eea` |
| Parameter 2 | `80d1a7fae6dd881520f1d7242a179ed86dc751bb376d2f7f33e9e682255587f9` | `27ba836bf55f4d29ee94a18cd7c8f4bef9fb64d34f5a71c6fd823f0e94db5ca9` |
| Parameter 3 | `ebc57932c57fdbd19d74bd4ca3f28d1eee3b787e064fa30b85d23a02ebf22e4d` | `2faf7f8b1bc9b18aec675812ec2d512a5baae9879df790bc9d82cded4fbb7bef` |

The addressed request SHA-256 is
`d9b21e68e7da5dd5b6e2a4035d8debe6d645888f541a0971a4be4114c3d95d9f`.
The scoped ROMs, raw captures, and phase-matched signed comparisons
are under
`Accu64Validation/runs/80d1a7fae6dd881520f1d7242a179ed86dc751bb376d2f7f33e9e682255587f9/`.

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
[Fixture and decoder](../rsp.md#sustained-wrapping-dmem-dma-under-cpu-and-vi-load)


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
[Fixture and decoder](../rsp.md#sustained-dmem-dma-cpu-ring-placement)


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

[Fixture and decoder](../rsp.md#clean-d-cache-refills-during-wrapping-dmem-dma)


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
[Fixture and decoder](../rsp.md#dirty-d-cache-victims-during-wrapping-dmem-dma)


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
[Fixtures and controls](../rsp.md#maximal-dmem-dma-under-concurrent-cpu-dp-and-vi-work)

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

### Fixed-placement CPU rate and VI interaction

The strengthened #1035 row passed on an NTSC Expansion Pak console
in 629.6 ms after cold direct SummerCart64 boot and 612.0 ms after
the #1036 and #1037 holdouts. Both holdouts passed. Each Default
dispatch retained its 16 visits. Parameter 1 passed all 12 visits
on each of two additional cold boots, including every payload,
completion and acknowledgement guard.

Parameter 1 used the original SP source `0x400000` and CPU words
`0x295840`. The CPU ran all three treatments through the same
`0x801a6000` train image, with 72 additional NOPs per paced
uncached load. DP had drained before SP release. The captures
matched launch halfline 192 and checkpoint halflines 194 and 224.
The RI snapshots retain enabled refresh and bank parity.

At +49,152 Count, each interval below subtracts matched cursor brackets
within a reciprocal traversal. The table gives the outer limits over
the retained traversals without mixing their inputs.

| Contrast, bytes | Two console boots | Supplied ares build |
| --- | ---: | ---: |
| Visible CPU penalty minus blank CPU penalty, uncached minus cached | +1,920 to +8,640 | −8,248 to −264 |
| Paced minus uncached, blank | +42,776 to +45,272 | +50,784 to +52,648 |
| Paced minus uncached, visible | +38,856 to +41,864 | +45,784 to +48,480 |

At that checkpoint the visible console cursor brackets are
352,384–354,480 bytes cached and 261,240–262,528 bytes uncached.
Ares gives 361,920–368,200 and 251,240–252,136 bytes respectively.
The corresponding console load counts are 7,841–7,922 cached and
1,178–1,198 uncached. The paced visible train completes 676–680
loads. The early signed interaction varies across traversals.
The ROM scores the early absolute cursor intervals and load
counts separately. These witnesses resolve the late interaction
and leave grant ownership open.

The scored diagnostic ROM SHA-256 is
`bb73f6338e8bbb2d44b228fd1a7b9366c354e5107033cdf563156ff1daea1d04`.
Its archive retains both raw packets, the unselected ROM,
the legacy text captures and the native replay with the exact ares
executable `d2caa02e195d9f90475da5e35b1c9318f58ba05f31ba864e0d6c384ee19bc50c`.
Addressed request SHA-256
`e81c35a60ac861e4e43dc9f37e0b84628e74597612173ed0dd4493e48d867c2a`.

### CPU read spacing and SP restart

[MDS1](../rsp.md#cpu-read-spacing-and-sp-restart) passed all 36
scored visits on each of two independent direct-SC64 NTSC
Expansion Pak cold boots and in a separate warm session.
Both Default #1035 dispatches, MDV1, #1036 and #1037 passed
in that session. MDS1 took 1,340 ms from the warm USB RUN
command to test end and remains on demand. Every live/parked
pair shared a release-relative Count bracket and the same
VI halfline at both scored cuts. RI refresh was enabled.

| Extra CPU clocks | SC64 parked SP | SC64 live SP | Ares 34d22b29 live SP | Predecessor live SP |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 2163–2181 | 1271–1276 | 1894–1897 | 1253–1259 |
| 1 | 2108 | 1250–1252 | 1261 | 1260 |
| 2 | 2107–2108 | 1247–1248 | 1256 | 1841–1843 |
| 3 | 2042 | 1250–1252 | 1259 | 1235–1236 |
| 4 | 1976–1977 | 1249 | 1257 | 1234–1235 |
| 5 | 1976–1977 | 1250–1252 | 1259 | 1235 |
| 6 | 1915 | 1248–1252 | 1256–1259 | 1233–1236 |

The table gives completed loads at +49,152 Count under
blank VI. In matched console traversals, the zero-to-one
step removes 19–24 loads and adds 1,152–2,968 SP bytes.
The one-to-two and two-to-three steps each stay within
five loads on hardware. Ares 34d22b29 removes 633–636 loads
and adds 50,016–51,440 SP bytes at the zero-to-one step.
The predecessor instead gains 581–583 loads and loses
49,248–50,528 SP bytes at the one-to-two step. Both pinned
builds pass the functional guards and fail the timing score.

With visible VI and live SP, the console has 1,188–1,202
loads at zero and 1,157–1,161 at six clocks. Ares 34d22b29
has 1,709–1,710 and 1,172–1,175. The data locate the
emulator throughput discontinuity in the spacing sweep.
Individual request and grant times remain unresolved.

Scoped ROM SHA-256
`9284a1600bc4cdf6f737a3caec52a5431212840e57982b3691261d414a19bbd0`.
Cold raw packet SHA-256 values
`84ba30571e36b8378d5b52a6956f1ccb36cbb1281adaeaa89d844dd0a1898d04`
and `a48e0455b87ea23795be7bb354a6b69655df84135c08a8d5ad2e1914d2be1030`.
The archive retains both native raw packets and the exact
addressed request SHA-256
`7367b112b659ec77757bd1daff22dc84fa1ab07742988a7f607f6867c57dbd4b`.

#### Signed step and plateau

The revised MDS1 verdict passed all 36 visits on each of two
direct-SC64 NTSC Expansion Pak cold boots and both warm dispatches.
The first warm dispatch followed Default #1035 and MDV1. The second
followed #1036 and #1037. Both holdouts and the closing Default
#1035 dispatch passed. MDS1 took 1,342 and 1,351 ms from USB RUN
to the test-end marker.

| Blank VI measurement | Observed across both visit orders |
| --- | ---: |
| Gap 1 minus gap 0 at +49,152 Count, CPU loads | −26 to −20 |
| Gap 1 minus gap 0 at +49,152 Count, SP cursor bytes | +1,408 to +2,952 |
| Gaps 1–6 between +4,096 and +49,152 Count, CPU loads | 1,148–1,152 |
| Gaps 2–6 minus gap 1 at +49,152 Count, CPU loads | −2 to +2 |
| Gaps 2–6 minus gap 1 at +49,152 Count, SP cursor bytes | −904 to +776 |

An earlier candidate rejected gap 5 at 1,258 cumulative loads.
The first train opened at +29…33 Count relative to release,
compared with +195…221 in the closest archived visit. Five of the
six extra loads were already present at +4,096 Count. Between
the first and fourth cuts, those visits completed 1,151 and
1,150 loads. The plateau verdict uses that interval and retains
the original observation cadence.

Offline rescoring of the pinned request packets found that the
corrected ares and Mupen builds both miss the signed CPU step
in each visit. Mupen also misses the between-cut plateau and its
cursor brackets at gap 1 span zero.

Scoped ROM SHA-256
`d4fec959fc45550a912ad620c08232d08fdcc67c539a1562c0fa2c684f2c851d`.
The archive preserves the rejected packet and the cold and warm
receipts for request SHA-256
`a5f25846c0d7012636f43288e1ccef577103a8c35eac3db7c29900302a95f9af`.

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
[Fixture and controls](../rsp.md#maximal-dmem-dma-under-concurrent-cpu-dp-and-vi-work)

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

## Single-row RSP DMA page seam

ROM SHA-256 `5bb895efe550600f6913e12b969f225044ae52b12dde85dd4e64a988bca02b94`,
source `c527cea`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 674-row batches had
246 exact matches, 143 timings in range, 262 observations, one expected
fault, the known EverDrive #139 difference and 21 planned skips. #1028
and #1031 matched in both batches and passed their targeted USB reruns.
The optical packets from boot A agreed with USB. The #24 timing
roundtrip gave 130 Count and #524 detected all four controllers.
[Fixture](../rsp.md#single-row-dma-page-seam)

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
`1000`. [Fixture](../rsp.md#single-row-dma-page-splits)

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
[Fixture](../rsp.md#incoming-imem-queue-with-the-same-destination-start)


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
reports. [Standalone schedule](../rsp.md#mixed-incoming-imem-and-dmem-fifo)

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
packets matched their USB reports. [Standalone schedule](../rsp.md#queued-wrapping-imem-dma-across-halt)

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
[Standalone schedule](../rsp.md#rsp-cursor-at-the-queued-write-offer)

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
[Standalone schedule](../rsp.md#queued-write-during-a-maximal-imem-read)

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
[Fixture and qualification rules](../rsp.md#rsp-side-mem_addr-during-imem-dma)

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
[Test schedule and acceptance ranges](../si.md#matched-dma-onset-runs)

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
[Test schedule](../rsp.md#reciprocal-cpu-and-wrapping-dmem-dma-bandwidth)

During IFR1 integration, the warm #1022 midpoint was −27,528
bytes, 28 bytes below the existing band. Both SP arms advanced
between the two source-cursor reads at opening. The median
reading-minus-parked interval from those brackets was
−27,888…−27,168 bytes. The unchanged baseline measured midpoints
of −27,176 cold and −27,048 warm in the same direct-boot setup.
The fixture now checks the median interval against the existing
band for #1022. Both cursor reads and the midpoint diagnostic
remain available in the raw report.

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

## Uncached loads at fixed VI lines

Tests 854–857 were integrated on top of `fa991ed` using the
[pinned libdragon SDK](../development.md#build-locally). Qualification ROM SHA-256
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
[Test schedule](../rsp.md#uncached-cpu-loads-at-a-fixed-vi-line-during-imem-dma)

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

## SP interrupt and DMA qualification

The SP interrupt and DMA controls were integrated on top of
`7b65c3d` and built with the [pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `5c8f62e173b961a869f10ce7d4e14cf1d52e8ec4b3b5625eb766f6b4e3677ee9`.

### N64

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
diagnostics for this guest schedule. [Test schedule](../rsp.md#sp-interrupts-during-rsp-dma)

| ID | Before ACK 1 | After ACK 1 | Before ACK 2 | After ACK 2 | Drained |
| --- | ---: | ---: | ---: | ---: | ---: |
| 292 | 229–313 | 411–495 | 615–696 | 833–874 | 8,308–8,392 |
| 293 | 549–568 | 613–697 | 715–853 | 785–1,037 | 8,026–8,244 |
| 294 | 549–568 | 612–697 | 711–867 | 771–1,047 | 8,023–8,209 |

### Emulator comparison

Sealed Mupen v22 ran the same ROM. Both MI.SP assertions and both ACK
clears matched in the two-assertion arms. The single-assertion control
also matched its MI.SP sequence. DMA BUSY was clear at all ACK
samples, setting failure bit 8 in each row.

### USB and optical verification

The cold report sent 32,644 bytes in 0.159 seconds.
Reruns of IDs 24, 524, and 292–294 returned complete batches. ID 24
measured 130 Count within its 129–130 range, and ID 524 recorded all four
controllers. The three corrected 640×480 screenshots matched their
corresponding USB reports.

## D-cache tag and eviction controls

The D-cache tag and eviction controls were integrated on top of
`f6d687b` and built with the [pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `668addfc1eb7fd77c457a0feb28a8b653cdcf8cda510c3e5450052d4f035a273`.

### N64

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
[Test schedule and standalone packet](../rsp.md#d-cache-hit-writeback-tag)

### Emulator comparison

Sealed Mupen v22 ran the same ROM. All three TagLo reads were zero.
Both conflict arms read the external store through KSEG0 and left it
in backing RAM after the replacement. The control therefore lacked
the dirty eviction writeback observed on N64.

### USB and optical verification

The cold report sent 27,385 bytes in 0.144 seconds.
Reruns of IDs 24, 524, and 289–291 returned complete batches. ID 24
measured 130 Count in its 129–130 range. ID 524 recorded all four
controllers. The three corrected 640×480 screenshots were checked
against the corresponding USB reports.

## D-cache Hit Writeback tag control

The D-cache Hit Writeback tag control was integrated on top of
`581acfe` and built with the [pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `f8fed4fa1e23ef15d66f6a04d6575514c3ffa7317c386c2cd162911ab5435b22`.

### N64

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
[Test schedule and standalone packet](../rsp.md#d-cache-hit-writeback-tag)

### Emulator comparison

Sealed Mupen v22 ran the same ROM. It read TagLo as zero in both
phases and returned the new word in both backing reads and DMA
payloads before writeback. The provisional cache model in the
standalone comparison reported the physical tag with clean-state
bits after writeback.

### USB and optical verification

The cold report sent 26,827 bytes in 0.129 seconds. Reruns of IDs 24,
524, and 289 returned complete batches. ID 24 measured
129 Count in its 129–130 range. ID 524 recorded all four
controllers. The three corrected 640×480 screenshots were checked
against the corresponding USB reports.

## RSP-issued IMEM DMA alignment

The RSP-issued IMEM DMA alignment tests were integrated on top of
`9143aa8` and built with the [pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `174758dff5a5ec8da07126f957f7075776b607fc8cabff6f474f161a1edbfea0`.

### N64

An NTSC N64 with an Expansion Pak and EverDrive-64 X7 booted the ROM
from volatile USB after a 5.025-second power-off interval. The controller
fixture supplied neutral input on ports 1 through 4. The cold batch
completed all 372 rows with 184 exact matches, 108 timings in range,
78 recorded observations, and the expected breakpoint. ID 139 recorded
the usual EverDrive `VI_CONTROL = 0x00013002` difference.

All four alignment arms matched at boot and on targeted USB reruns.
The payload at IMEM `0x13f0–0x13ff`, the eight guard bytes on either
side, both aligned terminal cursors and drain status matched in
each arm. [Test schedule and controls](../rsp.md#imem-dma-address-alignment)

### Emulator comparison

Sealed Mupen v22 ran the same ROM and passed all four alignment arms.
The game trace that motivated the test used a provisional cooperative
Mupen path.

### USB and optical verification

The cold report sent 26,449 bytes in 0.136 seconds. Reruns of IDs 24,
524, and 285–288 returned complete batches. ID 24 measured
130 Count in its 129–130 range. ID 524 recorded all four
controllers. The three corrected 640×480 screenshots were checked
against the corresponding USB reports.

## Bracketed CPU cache and RSP DMA visibility

The bracketed CPU cache and RSP DMA tests were integrated on top of
`c84113b` and built with the [pinned libdragon SDK](../development.md#build-locally).
ROM SHA-256 `7f7f53b0eefcfc8398dc42a35da5b76ce19e7d99f1334d7856c16bc957ed8b76`.

### N64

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
matched their exact expectations. [Test schedule and controls](../rsp.md#cpu-to-rsp-cache-publication)

### Emulator comparison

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

### USB and optical verification

The cold report sent 26,183 bytes in 0.133 seconds. Reruns of IDs 24,
524, 279, 280, and 281 returned complete batches. ID 24 measured
130 Count in its 129–130 range. ID 524 recorded all four
controllers. All raw cache readbacks and the three corrected 640×480
screenshots were checked against the corresponding USB reports.

## Corrected active-IMEM DMA cursor tests

The corrected active-IMEM tests were integrated on top of `a99a08b` and
built with the [pinned libdragon SDK](../development.md#build-locally). ROM SHA-256
`0168a3fd5c192122ae975da14c4404ff06acdb55f3a0682701802235f39d1e80`.

### N64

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
[Test schedule and standalone evidence](../rsp.md#rsp-side-mem_addr-during-imem-dma)

### Emulator comparison

Sealed Mupen v22 ran the same qualified ROM. It recorded zero busy
brackets in all three arms and passed the final controls.

The pinned ares v15 runner timed out in the existing DAC checks on the
full ROM. The diagnostic build with
`ACCU64_SKIP_TESTS='412 413 414 415 416 417'` completed with SHA-256
`ac6070910c5fd446f8a8033eab6a9de7377d9ba5096d763b3f61d1fc85cb87ee`.
It recorded 23 busy brackets each in the long and boundary arms, zero
qualifying brackets, and matching final cursors. The short arm
recorded zero busy brackets.

### USB and optical verification

The cold report sent 26,128 bytes in 0.131 seconds. Reruns of IDs 24,
524, 282, 283, and 284 returned complete batches. ID 24 measured
129 Count within its 129–130 range. ID 524 recorded all four
controllers. The raw RSP brackets and three corrected 640×480
screenshots were checked against the corresponding USB reports.

## CPU-to-RSP cache publication

The CPU-to-RSP cache publication tests were integrated on top of `e33dff4`
and built with the [pinned libdragon SDK](../development.md#build-locally). ROM SHA-256
`e000f914d2f5cf918a1c0d7c8df73ec19db1cbb40bb429dabc61c546f34687c4`.

### N64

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
[Observed words and controls](../rsp.md#cpu-to-rsp-cache-publication)

### Same-ROM Mupen comparison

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

### USB and optical verification

The cold USB report sent 25,098 bytes in 0.123 seconds. Reruns of IDs 24,
524, 279, 280 and 281 each returned a complete batch. ID 24 measured
129 Count in its 129–130 range. ID 524 recorded all four controllers.
The three corrected 640×480 screenshots decoded to the corresponding
USB records for the batch 1 summary and first results page and the
batch 2 timing detail.

## Long SP DMA and COP1 timing

The long SP DMA ROM was built with the [pinned libdragon SDK](../development.md#build-locally)
from the Accu64 timing changes based on `3ec0294`. A clean rebuild
reproduced the compressed ROM byte for byte. ROM SHA-256
`49c3824f213611aadf81ef9007732caf58353d5fa3289b19601cd51f66e60cd6`.

### N64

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
[Boot checks](../boot.md) · [COP1 timing](../cpu.md) · [RSP controls](../rsp.md)

### Long RSP DMA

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
[Test schedules and diagnostics](../rsp.md#progressive-long-reads)

### Same-ROM Mupen comparison

The exact COP1-cache Mupen movie bundle, manifest SHA-256
`bd30bf0f629868a59061119a2a4086c32cb35e03a88a73c04cc690d7b56501a3`,
ran the same Accu64 ROM. At +1,099 Count for DMEM and +1,055 Count for
IMEM it already reported cleared BUSY and the terminal cursor. The early
DMEM load returned the final tag `0x684d1fb7` with BUSY clear on both
sides. The terminal payload and address checks passed. The complete
failure bitmaps were `0x6c` for DMEM and `0x4c` for IMEM.

### USB and optical verification

The screenshot boot sent 23,523 bytes of text in 0.108 seconds from
the first bytes to the end marker. USB reruns of IDs 24 and 524 returned
complete batches. ID 24 measured 130 Count against its 129–130 range.
ID 524 recorded all four controllers. The six progress reruns returned
complete batches and updated the selected row's raw trace.

The three corrected 640×480 captures show the cold-boot summary and
first results page from batch 1, and the ID 24 timing detail from batch 2.
All three optical grids agreed with the corresponding USB report.

## First CPU STATUS after short-DMA BREAK

Two direct SummerCart64 NTSC cold boots ran all 1,872 visits of
`RUN 1508 00000003` on ROM
`4c2ddabdfbb60824244bfa987a08f7d92393490288762f57a931a8b2b99d08d6`.
All visits passed. The three existing #1508 scopes passed in both
boots, with their original linked timing routines and formats.
The six CPU launch labels were present on both boots for each
observer and program.

| Program | Cold A first HALT+BROKE poll | Cold B first HALT+BROKE poll | Pinned ares first HALT+BROKE poll per replay |
| --- | ---: | ---: | ---: |
| 8-byte DMA, immediate BREAK | 12 × `0047` | 11 × `0047`, 1 × `0043` | 12 × `0043` |
| 8-byte DMA, one store, BREAK | 12 × `0047` | 12 × `0047` | 12 × `0043` |
| Dry BREAK | 12 × `0043` | 12 × `0043` | 12 × `0043` |

At the 12-NOP cut in the two DMA programs, both consoles return
raw SP_DMA_BUSY=1 and the ares replays return 0. The status and
raw-BUSY read brackets intersect on every phase-matched comparison
at this cut. Their pooled release-relative brackets are +8 to +22
Count on console and +8 to +21 on ares. The same-cut STATUS records
`0047`, `004F` or `004C` on silicon. At the 32-NOP cut both
measure raw BUSY=1. Silicon gives STATUS `0047` and ares gives
`0044` with intersecting CPU apertures. The 48-NOP STATUS samples
give `0043` on both. The settled PCs are `020` and `024` for
the immediate and one-store programs, respectively. Earlier
aligned SP_PC samples include values outside the authored body
while running and are retained separately.

All 16-NOP DMEM cuts in the two DMA programs return the copied
word on hardware, in brackets of +10 to +37 Count after release.
Both ares builds still return the sentinel there and return the
copied word at the 32-NOP cut. The DMEM instruction can wait and
reports what the CPU received. Both destination words, the store
marker, the terminal cursors and separate IRQ ACK match.

First-BROKE positive read samples in the DMA programs span +18 to
+34 Count on console and +33 to +46 on ares. The paired upper
endpoint is +12 to +14 Count later on ares. Independent first
raw MI.SP positive samples span +15 to +24 on console and +33 to
+46 on ares, with paired upper endpoints +22 to +23 later.
The full last-negative to first-positive edge brackets overlap.
These intervals keep CPU polling response separate from the
unobserved exact BREAK, interrupt and DMA retirement clocks.

Ares `4c6e9c9` and `70305656` share RSP object SHA-256
`17a54eab2639cdafaba535df5ee9dff8141026dcc73b3e31304f7d7e745c0f9e`.
They produce byte-identical fixed-entropy packets on this ROM.
One ordinary-entropy cold replay of each reproduces the relative
timing and STATUS, BUSY, DMEM and IRQ results. Early SP_PC words
vary with entropy. Each replay fails the overlap check
in both DMA programs. All per-visit read, final DMA and ACK
guards pass.

The separate B3956 `flow/sham-status` ROM
`8402c800983b5e2fd85f98939df03c2dfaac84ce0172e8316f756ded352f8c2e`
and raw physical packet
`b8cadf5ce571f8ba9961b0b689d1b89373ebb7c20e9c777f17d3df15e3796741`
were rebuilt and reverified. The original packet records
`0047`, PC `E38`, the expected DMEM tag, final cursors and
raw MI.SP. Its historical native comparison retains both
ordinary-entropy status outcomes. The new scope's comparisons use
its own Count brackets.

The two scoped physical packets have SHA-256 values
`3d19494aa77986f72f823154f646246cd0cf93ee9f15db2d68783340b68cb620`
and `ea922d186d6ce78adf5e458af4ead241ac2001a53fe68aab9647c479d5917bcc`.
The raw packets, linked positions, B3956 input and native receipts
are in the Accu64Validation archive named by the scored ROM hash.

[Fixture and decoder](../rsp.md#first-cpu-status-after-a-short-dma-break)

## Short-DMA BREAK boundary across VI widths

Two independent 30-second-off direct SummerCart64 NTSC cold boots of ROM
`b1082ab65385e826e9793e8bf41fdabd04bdd4359a0c475809e1e8b7246b6a35`
passed all 2,304 SDB2 visits and the four earlier #1508 profiles each.
The original CPU sampler retains its linked address and instructions.
Both programs retain their original aligned offer, BREAK and marker PCs.
The SDB2 snapshots show that the paired VI register states differ only
in WIDTH. Scanout stays stopped with the vertical window empty.

At both widths, the immediate program reads `0040` at 9 NOPs and
`0040` or `004F` at 10. The one-store program reaches `004C` in the
same opening cohort and changes to `0047` in nearby visits. At 18 NOPs
raw MI.SP is high in 16 of 24 immediate-program samples per width and
zero of 24 one-store samples. At 19 NOPs it is high in 24 and 8,
respectively, and at 20 it is high in every sample. All of these reads
have their own release and observation Count brackets.

All 2,304 reciprocal width pairs have intersecting read brackets at the
same measured CPU launch label. All raw MI.SP observations agree across
widths, and 2,295 pairs agree on the recorded STATUS or MI.SP bit overall. The nine
differences are STATUS observations near an edge. Two are store-program
first-BROKE reads at the same label that reverse with visit order. The
pooled hardware first-BROKE positive brackets span +18 to +35 Count,
and first-MI.SP positives span +15 to +24. Their full last-negative to
first-positive intervals overlap across widths. These scopes measure
CPU-visible transitions and leave the internal BREAK issue edge open.

| First HALT+BROKE value `0047` | Width 0 | Width 320 |
| --- | ---: | ---: |
| Two hardware boots | 47/48 | 47/48 |
| Ares 70305656 sealed interpreter | 3/24 | 0/24 |
| Ares 70305656 sealed JIT | 12/24 | 24/24 |
| Experimental interpreter | 24/24 | 24/24 |
| Experimental JIT | 16/24 | 16/24 |

Each interpreter/JIT pair used the same executable and compiled RSP/MI
objects. The experimental version synchronizes SP/MI reads, caps halted
short-DMA service and applies the release edge with VI unconfigured.
Both experimental backends pass the aggregate and settled guards.
In the JIT trial, all 16 `0047` positive reads per width are outside
the corresponding hardware positive read brackets on the early side.
The other eight returns are `0043`. All 24 positive interpreter
brackets per width intersect hardware. At 16 NOPs both experimental
backends see raw MI.SP high in 24/24 visits per width, where both
hardware boots see clear throughout. On that cut the native MI read
bracket is 4–5 Count wider than matched hardware.

The scout additionally observed a legacy 96-NOP store/BREAK STATUS
of `0047` at +50 to +64 Count. The settled sample returned `0043` with
the correct DMA data, cursors and ACK. The legacy and width profiles
retain late BUSY as telemetry and require idle at the already
independent settled checkpoint. The raw scout remains archived.

The exporter-only B3956 direct-flow ROM
`501ec13edaa0b9bf2b3bf36b0ce9723eb4aaecfce7f1749e668e8d9644694e1b`
and physical packet
`b7221c114984273dc7df12f36b618eb9a6a1c7a334e8a8a9590926319334c362`
remain a separate holdout. The packet reproduces all 16 original
console records. The sham has `0047`, PC `E38`, MI.SP asserted and
the original DMA tag and cursors.

The Accu64Validation archive named for the scored ROM preserves
both raw hardware runs, all four original scope holdouts, same-binary
native replays, and the direct B3956 receipt and packet.

[Fixture and decoder](../rsp.md#short-dma-break-boundary-at-vi-widths-zero-and-320)

## Medium single-row SP DMA visibility

Two independent direct SummerCart64 cold boots on an original NTSC N64
with an Expansion Pak completed all 1,406 MRH1 functional visits each.
The runs used four neutral controllers, the same EEPROM seed, and at
least 30 seconds powered off. The fixture stops VI scanout after an
empty field and uses the same resident issuer and fixed CPU probe on
each visit.

The ranges below cover the two reciprocal visits on both boots. They
are conservative signed CP0 Count brackets relative to the offer as
observed by the CPU. RSP-local observations signal one instruction after
the read. The CPU polls Cause around that signal. Negative bounds on
outgoing-word visibility include the uncertainty of the load and the
offer bracket.

| Transfer | RDRAM placement | Head | Tail | BUSY retirement |
| --- | --- | ---: | ---: | ---: |
| 72-byte read | contained | 12 to 28 | 17 to 33 | 17 to 33 |
| 72-byte read | 32 bytes before boundary | 12 to 28 | 22 to 43 | 22 to 43 |
| 200-byte read | contained | 12 to 28 | 32 to 48 | 32 to 48 |
| 200-byte read | 32 bytes before boundary | 12 to 28 | 37 to 58 | 37 to 58 |
| 112-byte write | contained | −16 to +34 | −16 to +34 | 7 to 28 |
| 112-byte write | 32 bytes before boundary | −11 to +26 | −7 to +41 | 17 to 38 |

The four-descriptor BREAK bracket shifted by +47 to +63 Count in both
incoming sizes and by +37 to +53 in the outgoing size. Each contrast
pairs crossings with contained rows in the same boot and visit and
includes the repeated offer loop. For the split 200-byte row, the
first sampled new head was at RSP slot 22 and the first sampled new tail
at slot 64 on all four quiet visits. All four quiet visits
expose intermediate source cursor values of +32 and +160 bytes.
The separate BUSY and tail brackets overlap. The mapped control showed a CURRENT plateau at
START+80. The nearby CURRENT apertures overlap the head or tail
brackets. The command and payload addresses differ, and the observed
progression leaves the RDRAM grant order open.

Both pinned emulator runs pass all 1,406 data and guard visits. The
ares split-200 head, tail and BUSY transition all fall in the same
slot-22 to slot-24 pair. Ares reports the original and terminal source
cursors. Mupen has the terminal source cursor throughout and observes
completed data and idle BUSY at the earliest local cut. These timing observations have no
guest timing verdict.

| Evidence | SHA-256 |
| --- | --- |
| Scope ROM | `ef4194b2b62396082abe31417e2e247ee6b3f5901566651452be33b5199933a8` |
| Console A MRH1 | `743b107479054e4770b64cdaf164b98e5f0b8ce4f790326cece409ff883ede0a` |
| Console B MRH1 | `e7f20ffd872abaac056ab055ff07a357c80f541a72a627577d77db5ec4cb28d1` |
| ares MRH1 | `0372abd6c4b430452a7cb03685b45e7ca9d2d648656dcf48227f5d728341c96a` |
| Mupen64Plus MRH1 | `61a08f01c0beff5cd9ffb2386889c40686791309b3e17aed9f19b3d46e787ea5` |
| Reference lock | `df2222749f2de787993be80ca16539df2cab3b8ace1eb43829dfd2ab8dbe4f1a` |
| Handoff at intake and qualification | `18ef268e3e45332487d32fdb7050a074cafafe702cecd332bfa56797e4c90607` |

The raw mailbox captures, component receipts and full ROM pair are
archived under the Default ROM SHA-256
`30e16a0ec452e078e3cf7be8a9506c042496244c0867f85264a4b72b8d171d67`
in the console validation archive.

## Mapped CURRENT progression across the medium SP read

Two direct SC64 cold boots complete all 188 MRC1 visits each and
provide all 34 phase-matched held/no-SP CURRENT comparisons per boot.
Both arms first advance at the sampled programmed +34 cut after SP
release, where CURRENT is START+32 with DMA and START+16 without
DMA. These CPU read brackets span +13 to +30 Count from the DPC END
offer. At the programmed +80 cut, START+80 and START+240 give a
signed −160 bytes in both reciprocal visits on both boots. The
measured brackets span +58 to +75 Count from END. At the +92 cut
the held cursor advances to START+128 or START+136, and at +208 it
advances to START+608 or START+616. This series retains native
response and progress differences separately.

The held +90 reciprocal read also returns START once per cold boot,
with intersecting measured brackets at the neighboring returned
values. The stored observations preserve these samples and their RI
state. Each visit still passes the final command drain, payload and
interrupt guards. The independent RSP reads put the first new head at
slot 22 and the first new tail at slot 64 on both boots. The dry
visits retain the old tags and idle BUSY.

At the +80 cut the pinned ares replay reads START+240 in both arms
and Mupen64Plus reads START+192 in both. They also report zero signed
contrast at +92 and +208. Console and emulator raw packets, signed
comparisons and both legacy on-demand holdouts are archived under
integrated ROM SHA-256
`04f78cc9bfdb3fc02c740c8f0a08a2a2a8f99afea52ee0b8604c8713f9d687e1`.
The MRC1 selector ROM SHA-256 is
`661f5a1bcc6ff3e60a7cbcdd73a4c3d55dc08000ac245e1329ae542193f82c95`.
[Mapped continuation setup and decoder](../rdp.md#mapped-current-progression-with-and-without-the-medium-sp-read)

## CPU SP_PC readback while running and at BREAK

SPC1 (`RUN 1508 00000005`) passed all 2,160 visits on each of two
independent direct-SummerCart64 cold boots on the NTSC Expansion Pak
console. The same SDB1 CPU load sampler used reciprocal order and all
six measured launch labels. Separate visits sampled SP_PC, SP_STATUS,
or raw MI.SP while the RSP used entry `0x180` or `0x760`. The
hardware ran with VI control zero, width 320, H_START zero and an empty
vertical window. The packets retain the programmed video and RI
refresh at both ends of the scope.

| 96-NOP SP_PC cut | Cold A, both entries | Cold B, both entries |
| --- | --- | --- |
| Immediate BREAK, dry or 8-byte read | `0x1a0` at `0x180`, `0x780` at `0x760` (48/48 total) | Same (48/48) |
| Running loop, dry | `0x120` (24/24) | `0x120` (24/24) |
| Running loop, 8-byte read | `0x96c` (16/24), `0xe20` (8/24) | `0xd6c` (16/24), `0xe20` (8/24) |

The 96-NOP SP_PC windows span +50…+66 Count relative to CPU release.
Every matching loop STATUS visit at that cut has HALT and BROKE clear
and every raw MI visit has MI.SP clear. The 16-NOP loop control sees
`0x44` (running and DMA_BUSY) in all 24 DMA status visits per boot
at +10…+26 Count. The loop later reaches its own
BREAK and returns `0x1b0` or `0x790`. Finite dry STATUS observations
bound the BROKE transition inside +5…+20 Count across the sampled
cohorts, with +6…+22 for the 8-byte read. The corresponding MI.SP
windows are +9…+19 and +10…+23. These are independent observer
brackets.

Running SP_PC produced nonzero words at both placements and varied
with DMA history and cold boot. Earlier transition cuts also produced
zero. The scope grades the terminal continuation PC, loop liveness,
payload, DMA cursor and ACK guards. It retains the running words and
signed timing as observations. After a scout forcibly halted the
branch loop from the CPU, 76 subsequent DMA visits retained the
primer cursor and destination guard. The repaired loop ran to its
own BREAK, and all DMA visits passed in the repaired scout and
both qualification boots.

Both pinned native stacks completed all guest guards. With intersecting
read brackets at the same measured launch label, the selected ares
matches 272/720 full PC words on either boot. Selected Mupen matches
343/720 on cold A and 344/720 on cold B. Neither matches any of the
48 late running-loop words on either boot. Ares returns many different
aligned words. Mupen returns the relocated word
`0x1a0` or `0x780` and reads MI.SP already asserted at the first
finite cut. Native-minus-console PC read bracket widths are −3…−1 Count
on ares and −1…+1 on Mupen. The comparisons keep full register
values, launch labels, requested phases and signed bracket differences.

The exact ROM, ELF, source bundle, raw packets and comparisons are in
`Accu64Validation/runs/a550f9813d31a68385981fa7c73ff3f0ab0dd8ccea7a891e21134246cf3515d1/`.

## Paired BUSY and tail publication for 72-byte reads

Two independent direct SummerCart64 cold boots passed all 312
MRH2 visits. The scope ROM SHA-256 is
`21457b9cb9cb2b9c5a92195901cd58fcc76c034ab5e75ee1e0cb454f44e85ebc`.
The console packet SHA-256 values are
`31ee0add359b36fc236557aab21f990e594d5f4158044a05c696d2a0346ea18c` and
`642eacfdb5fe3424e6070e3fc32d6c3837e2ec1b2c3bd691e4baaac4d405916f`.
The original MRH1 schedule on the same build passed 1,406 visits
and repeated the old-tail and idle-BUSY single reads at slot 28
for the contained descriptor.

At slot 28 the contained read returns the old tail followed by
two idle BUSY samples in every post-load visit. With a BUSY read
before the same tail LW it returns the new tail with both BUSY
samples idle. The paired markers span +70 to +78 CP0 Count from
release and the same-layout sham spans +65 to +73. The independent
contained BUSY reads first see idle at slot 27 and the tail first
reads new at slot 29 on both boots. The split read keeps an old
tail and two busy samples in both orders through slot 32.

The paired observations show that read order changes the tail
result at slot 28. The post-load reads establish the observed
old-tail-to-idle sequence within one visit. The unobserved
BUSY-clear-to-tail interval remains open. At slot 31 the
bracketed order gives old/busy in the forward visit and new/idle
in the reverse visit on one boot. The second boot gives new/idle
in both visits with intersecting marker brackets.

Both pinned native engines pass all functional guards and
return new/idle on all 80 live paired visits per engine. Ares
intersects all 252 local marker intervals per boot at slots 24–32.
Mupen reads Cause already asserted on its first poll for those
slots. The archive under the integrated ROM SHA-256
`0d636b7a1a07d01fda8909cadf604b76d49125825bc1cb9adfa0f64bfb7d1a95`
retains the packed RSP samples, the signed Count comparisons and
the separate native identities.

[Fixture and decoder](../rdp.md#paired-busy-and-tail-publication-for-72-byte-sp-reads)

### Single donor victim visibility

Two cold direct SummerCart64 NTSC boots with an Expansion Pak
passed all 210 SRV1 visits each. In each boot 18 of the 42
donor-dirty visits copied all four new words, and 24 copied all
four old words. Every clean and disjoint control copied only
the old donor words. The dirty disjoint case published its
own backing data, and the remaining 304 DMA bytes matched.

| Donor-dirty boundary | Nominal gate | Actual LW opening from release | Full LW aperture from release | Cause.IP2 from release |
| --- | ---: | ---: | ---: | ---: |
| Last all-new SC64 line | +244 | +250…252 | +250…276 | +345…355 |
| First all-old SC64 line | +248 | +253…255 | +253…279 | +353…362 |
| Last all-new selected ares line | +268 | +272…273 | +272…298 | +328…336 |
| First all-old selected ares line | +272 | +278…279 | +278…304 | +329…338 |

The independent SC64 cursor arms bracket the first public advance
at +272…294 Count, comparing the prior or unchanged cursor at
the +268 gate with +128 bytes at the +272 gate. The full LW
apertures overlap that cursor bracket. The table locates which
LW openings produced each line. Each cursor and donor readout
retains its own observation window. The CPU and RSP terminal
registers, raw MI.SP and ACK all passed.

The selected stack lock is
`4e7fe75976a0f69949f66e684d8f0b429db5fcf9532b65fbb2d02de06d953734`.
Selected ares `fae80ca4…` completed 210 visits and observed
30 new and 12 old donor lines. Selected Mupen core `94cf42c9…`
completed 210 visits with the visibility flag set. All 42
dirty-donor copies stayed old, and the earliest independent
cursor tap already returned the terminal address with IP2
asserted. The other guest guards passed on both engines.

The original six-LW sampler and RSP program retain their
instruction addresses and machine words. The distinct
single-LW sampler is installed at the documented fixed
address. The exact ROMs, USB frames, raw words and signed
comparisons are in
`Accu64Validation/runs/1093e3eb86a5642b17d0304ec198fb948b41490496630a22eb26b25e2f69e5e7`.
[Fixture and decoder](../rsp.md#single-donor-victim-visibility)

## Queued RSP-issued medium DMA successor

Two independent direct SummerCart64 cold NTSC boots with an Expansion
Pak pass all 716 MRQ1 visits each. The original MRH1 selector passes
all 1,406 visits on a separate cold boot. The compiled legacy #1156
Default body, MRH1 setup, and CPU and RSP images keep their linked
addresses and bytes. MRQ1 reuses the same warm CPU Cause sampler at
`0x801DB000`. The first and second RD_LEN PCs are `0x5D0` and `0x868`.

Both queued orders have BUSY set before the second offer. The
already-idle controls have BUSY clear before the offer and pulse
DMA_FULL in the first local slot, as do the queued arms. The first-only
control keeps FULL clear and its second buffer unchanged. Both
successor words remain old at slot 1 in all visits. For the queued
arms, the surrounding offer markers span +50 to +58 Count from release.

| Queued sequence | First sampled FULL clear and successor DRAM_ADDR | First new head | First new tail and idle BUSY |
| --- | ---: | ---: | ---: |
| 72→200 | Slot 13 | Slot 44 | Slot 80 |
| 200→72 | Slot 30–34 | Slot 64 | Slot 80 |

In every queued cohort the last old head's marker is +2 to +23 Count
after the first clear FULL marker. These are signed marker intervals
across matched independent visits. In one 200→72 cohort, slot 38 still
shows FULL and the first source after an earlier separate slot-30
visit reads clear and the successor source. The individual samples
are retained without imposing a monotone transition.

On the same ROM the pinned ares build matches both queued slot-1 FULL
and old words, and misses the four already-idle slot-1 FULL pulses.
It first changes to the successor cursor at slots 34 and 64 for
72→200 and 200→72, respectively. Selected Mupen gives clear FULL and
new words at slot 1 in both offered arms. Both reference runs complete
all 716 visits and retain correct settled payloads. Some selected Mupen
markers are already set at the first CPU poll. Their decoder intervals
are left-censored.

The scope ROM SHA-256 is
`5582048bd1e14ca8ef9cfb50c2eee6c3eab6ad13523b5c4f7781436c0d3c51af`.
The decoded [MRQ1 fixture](../rdp.md#queued-rsp-issued-medium-dma-successor),
raw packets, signed intervals, original MRH1 holdout and native
component receipts are archived under integrated ROM SHA-256
`c421a28c4a0f2bd738fbcd1fb5081ca14585112a6355c9b932af893b6c14ed19`.

The integrated candidate passes the 1,090-row cold Default and warm
ALL batches with zero failures or unexpected skips. Both batches
also pass the independent #1157 fetch timing, #1158 visible-resume
ordering and #1163 ownership checks.

## Predecessor tail and queued DMA admission

Two direct SummerCart64 cold NTSC boots with an Expansion Pak pass
all 1,648 MRQ2 visits each. Both use the original MRQ1 RSP worker
and warm CPU Cause sampler. The table reports RSP instruction slots
after the successor offer position. First-only visits use the same
schedule with the offer replaced by a NOP.

| DMA sequence | First queued FULL clear | First queued successor cursor | Last old / first new queued predecessor tail | Last old / first new first-only tail |
| --- | ---: | ---: | ---: | ---: |
| 72→200 | 13 | 13–14 | 33 / 34 | 34 / 35 |
| 200→72 | 30 | 30 | 52 / 54 | 52 / 54 |

Every already-idle visit has BUSY clear before the successor.
FULL pulses at slot 1 and reads clear at slot 2, when the
successor cursor first appears. The predecessor tail is already new
at both cuts. In first-only visits, BUSY first reads clear at slot
33 for 72 bytes and slot 52 for 200 bytes.

On both boots and in both reciprocal visit orders, the adjacent
DRAM_ADDR→DMEM visits starting at slots 13–14 for 72→200 and
30–36 for 200→72 see the successor source `0x1B9BE0` followed
by the old predecessor tail. There are 18 such observations per
boot, with both RI endpoint bank values seen at entry and VI
CURRENT zero throughout. In independent visits,
the last-old tail's CPU marker minus the first-successor cursor's
marker spans +2 to +17 Count for 72→200 and +7 to +23 for
200→72. Those signed intervals include polling uncertainty.
The raw report keeps separate VI and RI snapshots for those visits.
The adjacent reads establish the order within a single visit.

On the same scoped ROM, pinned ares first samples the successor
cursor and new predecessor tail at the same sampled slot
(32 for 72→200 and 54 for 200→72). It misses the four
already-idle FULL pulses. Pinned Mupen samples the successor cursor
and new predecessor tail at slot 1 in both queued sizes. Neither
native packet has a successor cursor followed by an old tail.
The receipts retain the native guard flags and left-censored
Count markers.

The scope ROM SHA-256 is
`b865e8d7dd48afc9ed4920b57d0e0bdf6369a49b93927d7b14433fd9b1fb56f5`.
The [fixture and decoder](../rdp.md#predecessor-tail-and-queued-dma-admission),
raw packets, signed intervals and native receipts are archived under
integrated ROM SHA-256
`cca9af2f35ec296e5ad0d24336820efebe1ca23ee158c9b30836c71f824454ca`.

The original MRQ1 selector passes all 716 visits on a separate cold
boot. The 1,090-row Default and warm ALL reports have zero failures
or unexpected skips. Both pass the strict #1157 fetch timing, #1158
visible-resume ordering and #1163 ownership checks.

## Third SP read during predecessor drain

Two direct SummerCart64 cold NTSC boots with an Expansion Pak pass
all 296 MRQ3 visits each. The linked MRQ1 and MRQ2 RSP images and warm
CPU sampler retain their bytes. MRQ3 keeps the first two length writes
at IMEM PCs `0x5D0` and `0x868`, with the third at `0xB14`.

| First two descriptors | Third offer while FULL still occupied | Repeated third-source substitution | Third offer with successor public, FULL clear and predecessor tail still old |
| --- | ---: | ---: | --- |
| 72→200 bytes | Slot 11 leaves the third destination alone | Slot 12 | Slots 18, 20, 24 |
| 200→72 bytes | Slot 27 leaves the third destination alone | Slot 29 | Slots 35, 36, 38, tail-first observer |

In 15 corresponding visits on both boots, FULL is clear and the
successor cursor is public before the third offer. The last
predecessor word remains old on both sides of that offer, and all
three descriptors reach their own destinations by drain. The
settled slot-160 offers also reach the third destination. In all
148 control visits per boot, the first two payloads are intact and
the third destination is unchanged.

Eight corresponding near-edge visits on both boots route exactly
32 bytes from the third source into the start of the second
destination. The second payload's remaining words and guards agree
with the two-descriptor control. The third destination stays old.
Those visits finish with SP_MEM_ADDR `0x620` and SP_DRAM_ADDR
`0x1B9D00`. Each boot also has one substitution at a different
later programmed cut. The raw aperture and tags for those visits
remain in the packet.

At the decisive 72→200 slot-20 FULL-first cut, the post-offer CPU
marker minus sham spans −3 to +13 Count. The 200→72 slot-35
tail-first contrast spans +2 to +18 Count with the same beam and
RI-before values. Both are marker intervals across independent
visits. The bracketing local tail reads and final destination
words establish the admission result within each decisive visit.

The pinned ares run reaches the third destination in 40 of 148
offers and the pinned Mupen run in all 148. Both retain guest guard
failures and show zero second-prefix substitutions. The comparison
receipts retain all register taps and raw destination words.

The scope ROM SHA-256 is
`fd6c14e025d37908552d0ea89ee2951923a4c5db54d8a5f9d4a6bff10746e501`.
The [fixture and decoder](../rdp.md#third-sp-read-during-predecessor-drain),
raw packets, signed intervals and native receipts are archived under
integrated ROM SHA-256
`1d707d7bb8600456419385952794a2b85db6fe71241862852fb4db506fa77198`.

The MRQ2 selector passes all 1,648 visits on a separate cold boot.
The 1,090-row Default and warm ALL batches have zero failures
or unexpected skips. Both pass the strict #1157 fetch timing,
#1158 visible-resume ordering and #1163 ownership checks.

## Third SP read source, length and local address

Two direct SummerCart64 cold NTSC boots with an Expansion Pak pass
all 538 MRQ4 visits each. The third `RD_LEN` write remains at IMEM
`0xB14` for the 16-, 32- and 48-byte offers. In each second-target
substitution, the prefix copied from the third source is exactly the
requested byte count. The untouched suffix and both destination
guards survive. Terminal `MEM_ADDR` is `0x600 + length` and terminal
`DRAM_ADDR` is `0x1B9CE0 + length` in these visits. `RD_LEN` and
`WR_LEN` both return `0xFF8`.

With the original MRQ3 tail-read slot, all slot-11 visits for
72→200 and slot-28 visits for 200→72 preserve both original
payloads and leave the third buffer untouched. In 21 of those
24 visits the terminal cursors advance from the second bases
by the third request's length. The other three show the full
second transfer's cursor. One slot later, all 24 visits put
third-source data into the second target. One more slot later,
23 of 24 reach the third target. The remaining visit, a 16-byte
72→200 offer, leaves both original payloads intact.

Moving the tail read from −3 to −6 also moves the observed routing
transition. With that observer fixed at −6, advancing `MEM_ADDR`
alone redirects 47 of 48 third-target copies to the second target
at 72→200 slots 12/13 and 200→72 slots 29/30. The remaining
visit leaves both original payloads intact. The reciprocal CPU
post-offer marker apertures overlap in all 48 pairs. Advancing
`MEM_ADDR` shifts the signed marker brackets by −13 to +8 Count
across the short sequence and −13 to +3 across the long sequence.
Advancing `DRAM_ADDR` too leaves 47 of these 48 routes unchanged
and recovers one second-target substitution. `VI_CURRENT` is zero.
The direction of the `MEM_ADDR` effect persists in the 30 pairs
with matching RI-before as well as overlapping marker apertures.

The independent markers bound the release-relative offer to
+55…73 Count at the short-sequence priority cuts and +65…88 at
the long-sequence cuts with the original write placement. These
are envelopes across visits. The independent pre/post marker
passes reproduce the regular destinations for 106/108 and
104/108 groups. The marker brackets and every observed route
are archived separately to preserve the observer sensitivity.

On the identical scoped ROM, pinned ares and Mupen complete all 538
visits and route all 450 third offers to the third target. Both report
guest guard flags. The archive retains the raw emulator outputs,
loaded components and the separate physical marker intervals.

An independent MRQ3 qualification visit reached the slot-36 positive
control while FULL was still set and both source observations pointed
into the first transfer. The archived MRQ3 cartridge passes a fresh
296-visit replay. The maintained selector reacquires the gate only
when those conditions explain an untouched third destination and
both original transfers are intact. The offer position and acceptance
check stay fixed. Both maintained 296-visit cold repeats pass and
record zero retakes.

The scope ROM SHA-256 is
`f02404b7c2fb989edce4687ea328d1111e8faab2655a3a96cf94854564e71a7c`.
The [fixture and decoder](../rdp.md#third-sp-read-source-length-and-local-address),
raw cold packets, signed contrasts and the MRQ3 aperture record are
archived under integrated ROM SHA-256
`e035692d3ccdb83fcbf1ccfc8ea4e650cfafe7fd062a3aba4f1f55f4c8211212`.
The 1,090-row cold Default and warm ALL batches pass with zero
failures, unexpected skips or verdict changes against the main
baseline. Both batches pass strict #1157 fetch timing, #1158
visible-resume ordering and #1163 ownership checks.

### MRQ5 BANK acquisition after VI stop

The unchanged #2431 scope passed 64 visits on the original NTSC N64.
At visit 33, the first delay-192 arm in the reciprocal order, the
rise was acquired at +5971 Count from the line-8 closing stamp.
The other 31 BANK-anchored visits acquired it at +2983–2985 Count.
In both supplied emulator packets, visits 33 and 34 instead reached
the polling deadline with old BANK and no SP release stamp.

The guarded Default passed all 64 visits on a direct SummerCart64
cold boot with the Expansion Pak. All 32 BANK arms observed a fall
in the first guarded pair and a rise in the second. The accepted
BANK brackets were 64–67 Count wide. The eight guarded controls in
each observer scope exercised both acquisition paths. Five controls
across the two scopes used the first pair, and eleven used the
second after a fall. Release stayed at `0x801db044`. The live and
NOP arms retained their cursor, FULL, payload and terminal register
checks, and the marker brackets were 55–62 or 55–63 Count.

| Observer order | Passing visits | Repeated RI polls that timed out before release | Single RI reads with old BANK and +3 clocks | Matched VI_CONTROL reads that advanced BANK |
| --- | ---: | ---: | ---: | ---: |
| Forward first | 280/280 | 16 | 19 | 7 |
| Reverse first | 280/280 | 21 | 12 | 2 |

Every timed-out visit had advancing BANK in its independent
confirmations once repeated polling stopped. Both observer orders
covered all six DPC phases. The single-shot RI and VI reads used
the same fixed load at `0x801db4c4`. The matched VI observations
shared BANK direction, DPC issue phase, issue age from the beam
bracket and register return cost. All 176 VI_CONTROL observations
advanced BANK. Each inhibited RI read was followed by two
independent confirmations showing a retained bit and then a toggle.
The #1156 selector 6 MRQ3 holdout passed all 296 visits.

Default scope ROM SHA-256
`b5f6d22f3ad33199e2815a35f0936d2a667793174cfba4a1e7e108983addc887`.
Addressed request SHA-256
`0fbdc9f1672144bf2d7c0cf327f9a8ee204c218e6b3790fc5e870aca2ec5a253`.
[Bracket and observer protocol](../rdp.md#pre-offer-cursor-phase-sweep)

## Queued IMEM backing visibility and BUSY

IWA1 passed all 368 visits on each of two direct SummerCart64 cold
boots with a four-port neutral receiver and an NTSC Expansion Pak.
The scope ROM and archive are
`2e598ac88ba3e463c4babd15cc00146fcd0169fe1e03d8b4cc2b41ee6f115cd6`.
The two raw packets are
`a587fa4112413a98cf31f861409a0f319c77881315bb39ce12558592e2c65a64`
and
`efe8b2f7fe814c7d27e55d78f9649a42b1c1b205cbb8c28f2bc1517f49a4290b`.
Both checked the entire 2 KiB write, surrounding words, terminal
state and replay. The linked original #1106 and #1107 timing routines
were identical to main `c73c0952`.

Each column spans the independent forward and reverse bounds in
Count. The queued ages use the closing stamp of the final-row
cursor poll. The idle ages use the opening SP release stamp. The
idle worker executes the same WR_LEN PC with IMEM already seeded
and drains before the CPU halts it.

| Capture | Mode | First backing word | Last backing word | First BUSY clear bracket |
| --- | --- | ---: | ---: | ---: |
| Direct SC64, two cold boots | Queued | 463–514 | 670–719 | 687–715 |
| Direct SC64, two cold boots | Idle | 19–56 | 262–263 | 238–260 |
| Selected ares | Queued | 663–690 | 663–688 | 654–675 |
| Selected ares | Idle | 214–241 | 214–241 | 199–220 |
| Progressive-write ares | Queued | 504–541 | 702–732 | 703–723 |
| Progressive-write ares | Idle | 22–52 | 223–253 | 223–243 |

On the console the paired queued last-minus-first bound is
+166 to +249 Count. BUSY-clear-minus-last is −32 to +39 Count.
A forward BUSY tap on each boot still saw BUSY at 712–724 Count
after an earlier clear tap. The idle last-word bounds come from
an old-word read opening at +262 and a new-word read closing at
+263, on separate visits. These are observation apertures with
variable return latency. They leave the exact publication and
retirement order unresolved. Raw cursor visits preserve multiple
intermediate addresses, including `0x401280` and `0x401300`
near the queued first-word aperture.

Both pinned ares builds passed the 368 functional visits on the
same ROM. The selected build's first word was +149 to +224 Count
late in queued comparisons and +158 to +222 late from idle.
The progressive build separates first and last. Its signed
queued first-word bounds span −10 to +77 Count against the two
console captures. Its idle last-word bound is still 9–40 Count
early. Executable SHA-256 values are
`9a8aae262dbd3210437ddee041f89210395d3122142ec928518fa3f15d52eb4a`
(selected) and
`7a18db6d21670c1ad28ee36a36a1c1504f1a5197ee0636f71373f6c0b492c7dd`
(progressive). The archive retains all readback apertures and RI
state in each reciprocal comparison.

[Fixture](../rsp.md#backing-visibility-and-busy-of-the-2-kib-write) ·
[Packet and decoder](../results.md#iwa1-queued-imem-write-aperture)

The integrated Default ROM
`15ad6ea6d3604cb2db46d021b5ef1ed08b631b3feb250fef4b1cd09a25ae4c37`
passed all 1,242 result rows on the cold startup and same-boot
warm ALL, with zero failures, unexpected skips or changed
outcomes. The separate #1157, #1158 and #1163 checks passed in
both batches. Host checks ran 133 tests with seven optional
skips.

Main advanced to `68eee02c` with documentation and screenshots
during validation. After rebasing, the loaded bytes and placement
match the qualified candidate apart from the displayed Git revision.

## Counted RSP loop during an incoming IMEM transfer

Two direct SummerCart64 cold boots passed all 24 visits of
`RUN 396 00000004` on scope ROM
`10013d23d6554f36001267dd1ef1d52b24cd8f37318ba15648a392dcd2f653f8`.
The test uses NTSC, an Expansion Pak, four neutral controllers
and enabled RI refresh. It aligns to halfline 192 with an empty
vertical window and stops VI before release. On the console,
the release opens 29–30 Count after the closing beam stamp.
The pinned ares visits open at 25–26 Count. The packet retains RI words `0x7e3634` and `0x7f3634`.

| Release-to-Cause marker | Direct SC64, Count | Pinned ares, Count |
| --- | ---: | ---: |
| Dry, 128 iterations | 6,543–6,552 | 6,543–6,552 |
| Dry, 256 iterations | 6,928–6,937 | 6,928–6,937 |
| Active, 128 iterations | 7,731–7,740 | 8,033–8,043 |
| Active, 256 iterations | 9,221–9,231 | 9,953–9,962 |
| Paired active 256 minus 128 | +1,481 to +1,500 | +1,910 to +1,929 |
| Active increment minus dry increment | +1,087 to +1,124 | +1,516 to +1,553 |

The scalar latch reports 13,960 and 26,528 payload bytes on
hardware and 16,008 and 32,424 on ares. Each machine reports
the same values in its Count-only and Cause-observed visits.
The active 128-to-256 cursor increment is 12,568 bytes on
hardware and 16,416 on ares. Those latch values refer to the
separate RSP cursor instruction after the marker and before
WR_LEN.

| Halted tap, actual release age on SC64 | SC64 payload bytes | ares payload bytes | ares minus SC64, bytes |
| ---: | ---: | ---: | ---: |
| 6,405–6,418 | 2,288 | 2,160 | −128 |
| 7,301–7,315 | 9,984 | 9,856 | −128 |
| 8,197–8,212 | 17,808 | 17,296 | −512 |
| 9,989–10,003 | 32,816 | 32,768 | −48 |

The halted tap brackets intersect for every corresponding cut.
The CPU records HALT and PC at the common handoff, after the
single cursor tap. The halted post-handoff drain closes at 129,069–129,086 Count
on hardware and 129,025–129,048 in ares. This comparison
separates local RSP retirement from the largely overlapping
halted transfer. Marker publication and the exact start of the
per-parcel instruction stall remain unresolved.

The raw SC64 packet SHA-256 values are
`d4d4d576ea876b7f189e2514cb252b6cb4e2c6d79846243700a77b0b584e2b73`
and `82307e03d71a9bb3982276975f67570a9fa623ffbf8fbaec83de534402241ac4`.
Ares `4fd6942`, executable
`7a18db6d21670c1ad28ee36a36a1c1504f1a5197ee0636f71373f6c0b492c7dd`,
completed all 24 functional visits on the same ROM and was
357 Count above the upper band for the active increment minus
the dry increment. The archive keeps the pinned replay and
signed reciprocal contrasts.

[Fixture](../rsp.md#counted-loop-and-halted-incoming-imem-progress) ·
[Packet](../results.md#imt1-incoming-imem-loop-and-halted-cursor)

The integrated Default ROM
`86fbadf1f3dde3e8a39922fed5eb03e44b1e98aed0a1a3d33633c55f2e80a264`
passed its 1,242-row cold startup and same-boot warm ALL with
zero failures, unexpected skips or changed outcomes. Original
#393, #396 and #398 scores pass both batches. The #396
production decoder verifies all 18 original cursor receipts.
The fixed RSP images and warmed CPU observer retain their
bytes and addresses, while C collector addresses move.
The strict #1157, #1158 and #1163 checks pass both batches.
Host checks ran 133 tests with seven optional skips.

## Mixed SP read/write under mapped fetch

MRW1 (#1156 parameter `00000008`) completed 1,472 visits on each of
two direct NTSC SummerCart64 cold boots with an Expansion Pak. Both
visits of each condition used the same 320-byte row crossing,
eight-byte writer, fixed RSP offer PCs and independent warm CPU
observer. VI had stopped after an empty vertical window.

In the isolated predecessor visits, local BUSY at the reserved
successor slot was set in all 16 tight visits and clear in all 16
drained visits. Both-enabled visits saw local FULL at slot +1 in all
32 cases, including the drained arms. FULL at that cut alone cannot
identify which descriptor still owns service.

The first marker observation spanned 45–53 Count from release.
The successor marker spanned 50–58 tight and 170–178 drained.
These are separately observed marker and poll brackets.

| Tight order | Local read tail at slot +72 | Local read tail at slot +88 | CPU writer word at +80 Count |
| --- | --- | --- | --- |
| read then write | 8 new | 8 new | 8 old |
| write then read | 8 old | 8 new | 8 new |

At the mapped +128 Count cut, intersecting END/release and read/release
brackets gave the following CURRENT differences in bytes. Values are
ordered by boot and reciprocal visit. Absolute samples include all visits.

| Order | Tight CURRENT offset | Drained CURRENT offset | Tight minus drained on matched cuts |
| --- | --- | --- | --- |
| read then write | 160 | 232 | -72, -72, -72, -72 |
| write then read | 160 | 240, 400 | -240, -80, -240, -240 |

At the same cut, the fully intersecting tight quartets gave
-72 and -24 bytes
for both minus the two individual descriptors plus the sham, in
read-first and write-first order. The drained write-first quartets
varied across -160, +0 bytes.

The raw decoder retains the signed both-minus-singles interaction and
overlap status for each cut. The mapped cursor is a fetch witness.
The separate data and marker visits leave strict grant order and any
single per-descriptor penalty unresolved.

The same build passed the original MRQ2 scope. The cold Default and
warm ALL batches each completed 1,316 rows with no failures, unexpected
skips or verdict changes. Both manual run paths passed. The complete
and forced-incomplete optical exports matched their same-run USB bytes.

The first landing attempt found a #1160 raw-DP bound miss of
98 Count on its cold batch. Its warm batch and the corresponding
current-main batches passed. A separate capture restored the #1160
raw completion output and ran 16 repetitions. The cold miss did
not recur there or in four alternate visits following visible #1158.
The final build explicitly settles VI through an empty field before
#1160. It reports a stable normalized score from the original bounds
and retains the actual CURRENT and raw MI.DP intervals. Four paired
post-#1158 controls passed after the change. Their 16-row color-placement
raw-DP contrast was -365, -198 Count at the combined endpoints.
The earlier cold bound miss remains unlocalized.

## SRG1 incoming SP read pairs

[SRG1](../rsp.md#srg1-incoming-sp-dma-read-pair-granularity) passed
3,270/3,270 visits on each of two independent direct SummerCart64 boots.
The NTSC console used an Expansion Pak and four neutral controllers.
The qualified cold ROM is
`032cc99b08edc83f8a1f7d59c4c10b6f6f06957fdcde8e27426180d60185cf75`.
Its linked ELF is
`fb95408521413e0e8c314035919fe6e400c122867a05ed96cdf3eb60ccd32da5`.
The archive under the scoped ROM hash contains both cold packets, the
two exploratory captures, the decoder and exact native component pins.

At 64 and 72 bytes the first low one-shot BUSY slot is +23 on both
boots. At 72 bytes the word at DMEM +56 goes from old at slot +22
to new at +23. The word at +64 goes from old at +24 to new at +25.
At 144 and 152 bytes the first low BUSY slot is +36. In the 152-byte
row the independent last-word read is still old at +37 and becomes new
at +38. Across the 128-byte boundary, the +120 data becomes readable at
+31 on the 136-byte descriptor and the +128 data becomes readable at
+36. These are separately replayed read observations. The shared BUSY
steps alone cannot account for the data-visibility steps.

For 72 bytes, the poll cadences and starting slots put their nominal
last samples at +19, +21 or +25 across the physically paired visits.
The corresponding offer-proxy-to-BREAK brackets span +17…+38 Count.
The two offer-marker brackets are +61…+69 and +61…+74 Count from
clear-HALT. The late scalar BREAK spans +146…+154 Count with or
without the measured DMA. The dependent-use visits retain BREAK PC
and opening brackets independently of the long-tail value reads.
RI-matched dependent-use-minus-NOP brackets span -8…+13 Count and
all contain zero. The sampler does not resolve the local value-use
latency within those windows.

The raw packets retain distinct late or nonmonotone visits with their RI
endpoints. All seven BUSY samples later than their cohort’s first low
and all nine extended late-BREAK observations had different RI snapshots.
The wider exploratory capture observed an old destination load
at +80 on a visit with a changed RI snapshot and a fully correct settled
destination. Each sampled word in the qualified cold runs is wholly old
or wholly new. The stable-RI table includes the independently sampled
halves of selected qwords. The resolution and probe interactions leave
the internal transfer unit and the precise status-to-data ordering open.

The selected ares and Mupen under SM64 reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
passed all 3,270 function checks. Their worst scored BUSY observations
were respectively +2 and +1 scalar slots against +42…+46 on console.
RWE1 and LBP1 remain separate controls. Their linked RSP images have
the same addresses and bytes as on the published main baseline.

The integrated ROM built from `454af879` on `19fdb251` is
`f36059fa8ea7ddbc5fc4ee6a904ca3243483e21e8a8c5a46d2b6fb9eec39299d`.
Cold Default and same-boot warm `ALL` each completed 1,324 rows
with zero failures and 249 expected skips. All inherited verdicts
matched the corresponding baseline batches. The host suite ran 165
tests with nine optional optical skips.
A controller-menu run also passed. Its complete 261,712-byte USB
packet matched the optical decode and identity over 64 screens.

## SBT1 SP DMA_BUSY poll trains

Both independent NTSC direct SummerCart64 boots pass all 586 #2410
visits. All 586 ordered BUSY, tail or anchor tuples agree, with
intersecting release and marker apertures at every corresponding arm.
RI_LATENCY remains `0x0f`, the resident CPU LW takes 2 Count, and the
original polling loop takes three iterations for both the contained
64- and 72-byte reads, with BREAK 85–95 Count after CPU release. The dry
anchor takes zero iterations and brackets BREAK at 69–79 Count.
[Geometry and observation order](../rsp.md#sp-dma_busy-poll-trains-and-single-taps)

For 72 bytes, the table pairs the end of the BUSY sequence with the
independent tail visit. Bits list the earlier reads in chronological order
and then the final BUSY value. The two-read visitor places its earlier
reads ten and five slots before the sample.

| Scheduled slot after RD_LEN | Single sample | One BUSY read five slots earlier | Two earlier BUSY reads |
| --- | --- | --- | --- |
| 21 | 1 / old | 10 / old | 110 / old |
| 22 | 0 / old | 10 / old | 110 / old |
| 23 | 0 / old | 10 / new | 110 / new |
| 26 | 0 / new | 10 / new | 100 / new |

At slot 21 the four- and six-slot predecessor controls keep the final
BUSY bit high. At slot 23 they keep the old tail. At slot 26, the
five-slot predecessor reads high alone and clear when the earlier slot
16 also reads BUSY. The same phase-controlled comparison brackets the
marker at 69–79 and 74–84 Count, respectively. The dependent and ready branch pair at
slot 26 gives the same final data and BUSY values, with the dependent
marker at 74–84 Count and the ready marker at 69–79. Their conservative
signed difference is −5…+15 Count for both the branch and two-read
comparisons. The slot-21 and slot-23 marker differences lie within
−10…+10 Count. These apertures keep the exact MFC0 issue and DMA
publication times open. The ROM grades the stable sampled values,
opening overlap and marker intervals, with independent guards for
payload, cursor, and IRQ acknowledgement.

The scoped ROM is
`85c54b0f1f625416bea59c72e8e23355cd9a9b98c7be0750ecf4976680268832`.
Its cold packets are
`24423f8a79d69b7b1a49cf9f1c467982e62f89c57b2505d3945ef06efee85837`
and
`33b4384ef38b5c137ca33736c47418c8bf01e45b9b14e09bb7f3b935a8165202`.
Pinned ares completes 586 visits with 380 matching tuples and 582
intersecting marker brackets. Its 72-byte anchor takes four iterations.
At slot 26 it returns 110 and keeps the old tail in the two-read visits.
Pinned Mupen reaches the bounded RI BANK-edge timeout before SP release.
The native reference lock SHA-256 is
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.

The console packets, exact ROM and ELF, scoped decoder, native replay
receipts and signed pairs are under
`runs/85c54b0f1f625416bea59c72e8e23355cd9a9b98c7be0750ecf4976680268832`.
The addressed handoff revision is
`a9f6e4a03fd62e1d1a952302fdeca1a4eb5963b74be923954646a9079775b318`.
The first interactive run after cold startup takes 113.45 ms,
including overlay load. The scoped and integrated builds use identical
SBT1 overlay bytes with SHA-256
`a82f19b28fc28286ebafcab2d7310665eef94fccfec88816194c08ef07912105`.

### Last CPU prime and SP publication

Both original NTSC direct SummerCart64 boots pass all 588 SBQ1 #2411
visits and agree on all sampled tuples. The prime opens 66–67 Count
after the rising RI BANK bracket closes. RI BANK advances from
`0x7e3634` to `0x7f3634`, VI_CURRENT is zero, and RI_LATENCY remains
at its initial setting. All 392 same-operation address comparisons on
each boot have overlapping release, CPU and prime brackets. The
resident CPU load takes 2 Count in every visit.

The table gives the first sampled slot with BUSY clear or with the
new tail on the 72-byte path. Independent visits sample the two values.
All slots 20–30 have single taps. The five-slot predecessor is sampled
at 20–24 and 26, so its final tap at 26 only bounds the late edge.

| Last prime address and operation | Single BUSY clear / new tail | Five-slot predecessor BUSY clear / new tail |
| --- | --- | --- |
| Source `0x522840`, LW or SW | 22 / 24 | 21 / 23 |
| Same-region `0x522040`, LW | 27 / 29 | by 26 / after 26 |
| Same-region `0x522040`, SW | 29 / after 30 | after 26 / after 26 |
| Other region `0x722840`, LW or SW | 27 / 29 | by 26 / after 26 |

The read treatments isolate a five-slot shift in the sampled clear
and tail transitions. The source-prime anchor takes three iterations
and BREAK is bracketed at 85–95 Count. Both alternate placements take
four iterations and bracket BREAK at 91–101. This also holds for the
64-byte anchor. In the 64-byte single taps, the source prime shows
clear and new at slot 22. Both alternate primes remain busy and old at
26 and show clear and new at 30. The dry anchor takes zero iterations.

The CPU read return-to-release brackets span 73–77 Count for the source
and 76–79 for both alternate addresses. The SW/SYNC arm spans 93–97
Count. Its prime issue brackets overlap the matching LW visits. Its
CPU return brackets are earlier and the external write completion time
remains unresolved. For 72-byte anchors, the conservative signed
alternate-minus-source marker interval is −4…+15 Count. The independent
marker brackets preserve this uncertainty in the internal completion
clock even where the ordered samples differ exactly.

The initial calibration retained a late-prime case at the same reciprocal
cut on both boots. The active prime record shares the D-cache index of
the bank witness line at that cut. The final image warms the witness line
before aligning and gates the prime at a fixed age after the RI sample.
The two fixed-age calibration boots reproduce the state table above.

The scoped ROM SHA-256 is
`f276ad24ae62841c29552c9d39cdd23c7b9e58be8cd63afa33db4477c6d9cf43`.
Its two cold guest packets have SHA-256
`190458f596e98d8d1a7c39f6586fac709bc0d241d71437677b587c9a2d3b4ce9`
and
`dae17215bc4a8c6f76434eacafdada2e4fd9dcb503abe12114706596839f3b98`.
The exact ROMs, packets and signed comparisons are under
`runs/f276ad24ae62841c29552c9d39cdd23c7b9e58be8cd63afa33db4477c6d9cf43`.
The addressed handoff revision is
`9ac00168edac3ba06c52602672cc12504f41ce347c3567078ffb920e2d6882f6`.

## BVR1 SP read publication across a BANK edge

Two direct SummerCart64 NTSC cold boots at each CPU deadline pass
all 256 visits. Both delays retain all 192 release-matched
comparisons per boot. The same-order cold pairs have intersecting
release brackets on all 256 corresponding visits at each delay.
The projected BANK edge has 20–32 Count uncertainty. Both BANK
polarities and the earliest and latest uncertainty endpoints remain
in the raw packets. These are timing brackets for CPU stamps.
They leave RDRAM grant time and the exact SP issue edge unresolved.
[Fixture and decoder](../rsp.md#sp-donor-publication-across-a-bank-edge)

The independent SP-only control completes in 347–357 Count
from CPU release at the separated `−768` and `+96` openings.
At `−312`, the IRQ is bracketed by 388–397 Count. The matched upper
endpoint increases by 40–41 Count and the RSP BUSY loop increases
from 9 to 17 reads on every visit at both delays. The copied
320-byte payload stays old throughout. This detects a refresh-phase
effect on SP service with the CPU data path parked.

In the DMA-off dirty-victim control, the largest excess for one of
the two early loads is 31–40 Count at the 168-Count deadline
and 35–38 at 176, relative to the separated 23/35-Count reference.
The largest fourth- or fifth-load excess is 31–38 and 38–41 Count
respectively, relative to 35. These peaks occur at different release
offsets. In dirty-donor visits at nominal −312, the fourth and fifth
CPU openings span −46…−4 and −10…+84 Count relative to BANK across
the two deadlines. At nominal −204 the first and second openings
span −31…+10 and −8…+70. At the separated controls, the dirty-donor
DMA copies the first three new lines at both deadlines. Moving the collision changes
the publication frontier while final backing and guards still pass.

| CPU deadline | Programmed release age | New bytes from donor | Selected load intervals |
| --- | ---: | ---: | --- |
| 168 | −312 | 48 or 64 | Fifth 76–92 Count |
| 168 | −204 | 32 | Second 64–67 Count |
| 168 | −180 | 32 | First 42–55 Count |
| 176 | −312 | 48 | Fourth 47–88 Count |
| 176 | −204 | 16 or 32 | First 22–60, third 47–65 Count |
| 176 | −180 | 32 | First 34–46 Count |

The original #1498 holdout passes all 304 unanchored visits on
the same cartridge. The copied CPU routine in BVR1 uses
`0x801aaa20` and the fixed stack entry `0x8019def8`, preserving
the corresponding I-cache and D-cache indices of the pre-change
runner. The calibrated Default uses 64 visits and takes 186.3 ms
through the USB preflight. Its two reciprocal orders and both
polarities cover the separated, fourth/fifth and first/second
opening groups at 168 Count. The full profiles preserve the
remaining offsets and the 176-Count deadline. An earlier 80-visit
preflight took 209.5 ms. At the separated release the source and
disjoint controls can swap total ordering when the longest load
moves between slots four and five. The scope retains that signed
contrast in the packet comparison while grading the DMA-off and
SP-only effects directly.

The first integrated ROM left SP BROKE set after its Default visit.
The warm suite caught it in the #39 state witness and in subsequent
SP ownership checks. The new test and the older single-victim scope
now compose SP, VI and MI mask restoration in one guarded cleanup.
Both scopes pass a same-boot run of #39 after the repair. The timed
bodies and cache indices stay fixed across the repair.

The integrated ROM SHA-256 is
`d55848d3d2037cd61e85fa28c94c3393d67a2b7ad1d57ce803ca952d3ed0a201`.
It was built from `18857b8c3b941c1538276b014c07c21dafaa4e66` with
libdragon `e356bf3f56f7` and an empty exclusion list. On an NTSC
console with an Expansion Pak, four neutral controller ports and the
same seeded 4 Kbit EEPROM, cold Default and warm ALL each report
1,451 rows and 258 expected skips. All 1,450 inherited verdicts
match `cecad2aa` from the original failure lease. The host suite
runs 181 checks with ten optional skips.

The archived Ares manifest gives source commit
`4b0ab484d0e560e3f63e95d917342e5e47ec409e` and executable hash
`b77d3e1db770411ee14f55afc36571fb45ca837ebc2b598968d181167de9112e`.
The executable is absent from that archive. The source-matched
rebuild used here has executable hash
`84b470b6dcf16bf9a829bfecd02843a30b4ee971330d5aaa57dcbdae7fed394f`.
It completes all 512 visits with no functional errors and gives
10 RSP BUSY reads and a 352–361 Count SP-only IRQ bracket at every
opening. At the 168-Count deadline and offset −204, it exposes 48
new bytes and a 54–55 Count second load. Hardware exposes 32 and
64–67 Count there. The two detailed comparisons retain the
actual release match and per-load residuals.

The two scope ROMs are
`36743e06ffae918f471846c9572f770d3144dc98249c9afdce025f734f1e528e`
(168 Count) and
`a788d834ddfacc9b4a14d385dafc440081d61841faadf935fedd6eebb277d27c`
(176 Count). Both ROMs and all four physical packets are archived
under the first ROM's hash in `Accu64Validation/runs/`.
The addressed handoff SHA-256 is
`2e5ee53253fa11a633aecb1ec7e4adbdc015cbe256d25a3491479b84bc0d5054`.

### BVR1 cache tags during SP completion

After the source move, both cold Default and same-boot warm ALL on
`a54a6ffb` failed #2474 with `BVR_BAD_TAG`. All 64 visits in each
packet started with six correct tags. The second final tag was
`0x6cc0` even in the SP-only case, where no CPU demand should have
replaced the victim. Every other verdict matched `0f3022a1`.

The first instruction in `observe` loaded `__boot_consoletype` for
`TICKS_FROM_MS(25)`. The SDK word at `0x8006c014` occupied D-cache
index offset `0x010`, the second victim line. This happened even when
the first poll saw MI.SP and never evaluated the loop condition.
The [shared observer](../../src/sp/sp_cache_refill.inc) now takes
the same 25 ms limit as an argument, computed before preparing the
lines. The [tag checks](../../src/sp/sp_read_victims_refresh.inc)
and timing bounds are unchanged.

With the SDK word still at the conflicting address, all 64 compact
visits and both 256-visit sweeps passed. A separate control moved
the SDK word to `0x8006c094` and the observer from `0x800819b4` to
`0x80081a00`. All 64 release brackets and the opening and closing
brackets for all 288 CPU loads overlapped their counterparts in the
repaired compact run. Both ROMs scored 24 Count against 22–24.

The rebased ROM `00396b9c` on `1ebfcb07` used the pinned RDK, no
exclusions, direct SummerCart64 boot, an NTSC console with an
Expansion Pak, four neutral controllers and seeded 4 Kbit EEPROM.
Cold Default and same-boot warm ALL each completed 1,505 rows
with 258 expected skips and no failures. Every verdict and skip
reason matched the corresponding baseline. #2482 and #2486 each
matched the exact cost for the opening phase in both builds.
#2474 scored 24 Count in both generations. The on-demand cases
#1497 and #1498 using the shared poll passed separately over USB.
The raw #1497 packet exceeded the scope mailbox capacity.

The original failures, control packets, ROMs and by-ID comparison
are archived under the final ROM digest in
`Accu64Validation/runs/30d22690dfb08a8936ec2e9bc002121a22da2e90f554c4aabc5a27281f704c5f/`.

## BRV1 one-shot data and BUSY on the 320-byte read

On the NTSC Expansion Pak console, the quiet read exposes byte 0 at
slot 24 for target BANK 0 and slot 22 for target BANK 1. Byte 312
becomes visible in the same nominal slot as DMA_BUSY clears for each
polarity. At the selected crossing, the first word is unchanged and
the final word and BUSY edges move 54 slots later. Each endpoint is
measured on its own RSP launch. Disjoint loads with intersecting
release brackets showed fixed-BREAK IRQ upper endpoints within one
Count of their matching data taps in both scouts.
[Fixture and decoder](../rsp.md#brv1-one-shot-visibility-of-an-in-page-sp-read)

| Nominal offset (Count) | Tap | BANK 0 last old/high → first new/clear | BANK 1 last old/high → first new/clear |
| ---: | --- | ---: | ---: |
| −768 | Byte 0 | 23 → 24 | 21 → 22 |
| −768 | Byte 128 | 42 → 43 | 40 → 41 |
| −768 | Byte 256 | 61 → 62 | 59 → 60 |
| −768 | Byte 312 and DMA_BUSY | 67 → 68 | 65 → 66 |
| −336 | Byte 312 and DMA_BUSY, two-slot sweep | 66 → 68 | 64 → 66 |
| −320 | Byte 128 | 42 → 43 | 40 → 41 |
| −312 | Byte 0 | 23 → 24 | 21 → 22 |
| −312 | Byte 256, two-slot sweep | 114 → 116 | 112 → 114 |
| −312 | Byte 312 and DMA_BUSY | 121 → 122 | 119 → 120 |
| −304 | Byte 128 | 96 → 97 | 94 → 95 |

Byte 128 at −312 can appear early or be delayed past slot 90.
In the reverse scout, the early and delayed samples separate into
projected BANK brackets with different lower endpoints. Their
uncertainty intervals still overlap. The separate offset sweep
produced new data at slot 70 on all six visits at −320 and old data
on all six at −304. Dense taps put the transitions 54 slots apart
in each polarity. At −292 all six byte-0 samples were still old at
slot 40. The compact grade selects these offsets directly. The broad
profiles keep the overlapping apertures at −312 (byte 128), −292
(dense byte-0 taps), −288 and −264 as diagnostic observations.

Both scored cold orders pass all 1,272 visits. Every corresponding
pair has intersecting projected BANK brackets. There are 44 sample
changes in the diagnostic apertures and the scored checkpoints pass
in both orders. The 56-visit compact Default passes in 138.654 ms
from USB dispatch through the guest's test-end marker. The earlier
112-visit compact variant passed its guest grade in 200.472 ms.
Removing the duplicate traversal retains all scored phases, taps and
both BANK polarities. The host suite runs 181 checks with ten
optional skips.

A source-matched rebuild of the ares trial at
`47ac6dbb0d208775e5d989ae40603803a7aa0b0a` reproduced the two earlier
BVR1 emulator packets byte for byte. Its BRV1 quiet first word became
visible at slot 5 and its quiet final word and BUSY transition were
at slot 63. At −336 it cleared BUSY between slots 110 and 112 for
BANK 0 and between 112 and 114 for BANK 1 in the reverse scout.
The corresponding hardware brackets were 66–68 and 64–66. The model
difference is already observable at the first word in the quiet case
and at the tail in the −336 crossing approach.

The original-console scope ROMs are
`8b96e9559fd16681f1a4562c5d34ad4a8176de0b5e46b66189022d3bf6e661cf`
(forward) and
`ea934081040dc6f57ac52fd7e19c5ad7d598cbba18e127cb2701e4bdb7d5a70c`
(reverse), built from `4e58a666da85f1916ff14250d063ff8ccf48c2d9`
with libdragon `e356bf3f56f7` and an empty exclusion list. The raw
packets, receipts and contrast grid are archived under the first ROM's
hash in `Accu64Validation/runs/`. The addressed handoff SHA-256 is
`86d7270b1c436fbe31be009029fbb1570ef0a4c16807416c775d17d3723fce0d`.

## MBB1 late incoming DMA and BREAK brackets

Two direct NTSC SummerCart64 cold boots with an Expansion Pak passed
all 252 short visits of #1108 profile 1 and all twelve original long
visits. The final early burst starts 4–8 Count later in the shifted
visit at a matched phase and cursor. Twelve warm CPU slots provide the
nominal six-Count difference. The original unselected #1108 row passed
in 1,545.966 ms from USB dispatch to test end. Warm order 1112, 1108,
393, 1108 passed with #1108 taking 1,521.654 and 1,537.832 ms. The host
suite ran 198 tests with ten optional skips.

Each physical boot yielded 24 early triples with overlapping release
and tail brackets and matching cursor, order and Count phase. The
table gives Count relative to the sampled primary-tail anchor with its
read uncertainty included. It uses the first finite bracket for each
event in each visit. A burst beginning after a transition contributes
a one-sided bound in the raw comparison.

| CPU observation | Late DMEM | Late IMEM |
| --- | ---: | ---: |
| Successor BUSY with FULL clear, after observed primary idle | +40…+102 | +40…+102 |
| HALTED and BROKE | +47…+112 | +46…+114 |
| Raw MI.SP | +54…+103 | +55…+102 |
| Successor DRAM cursor progress | +41…+106 | +40…+106 |
| Terminal successor DRAM cursor | +1094…+1152 | +1094…+1152 |
| BUSY clear with HALTED and BROKE set | +1105…+1164 | +1105…+1164 |

The late DMEM STATUS burst directly sees `040 → 044 → 047` in
13 early visits and the late IMEM control sees it in 16. A brief
`04C` appears in shifted early samples. It clears by the stable
successor windows and the RSP’s own late offer witness shows
BUSY with FULL clear. Every active-window STATUS burst gives
`047`; every matched MI burst gives MI.SP asserted. The drain
bursts move from `047` to `043`. All bounded paired HALT-minus-MI
intervals contain zero. Their envelope is −55…+51 Count for DMEM
and −55…+56 Count for IMEM. The fixture resolves HALT/BROKE
before BUSY clears and leaves the order of HALT/BROKE and raw MI.SP
within the early aperture open.

A regular cold paired replay of ROM
`3145496bfcae75f40e6de94f7f8f9ce20af5e2030afc10f03b3e3418a23d9ae7`
with the archived seed and four neutral controllers reproduces the
`0x1000` difference on Ares `ffa62d2b`. Both failing late-DMEM
repeats first sample `044`, then MI.SP and `047` within the same
long checkpoint. The long observer uses the first STATUS read for
milestones, so the reported HALT entry appears in its next poll
at `043` after drain. The second STATUS read establishes that
HALT and BROKE were already visible during successor BUSY on that
exact failing run.

On the new scoped ROM, the two named Ares builds `592439cc` and
`ffa62d2b` see HALT and BROKE while the successor is BUSY and pass
the retained long control. Both drain the late DMEM successor by
the +417…+457 Count first read of the +384 cut. Both drain the
late IMEM successor by the +930…+970 Count first read of the +896
cut. The original console is still BUSY at those cuts. Both builds
complete all offer, terminal and payload checks and fail the
stable active-window check in 36 visits.

| Evidence | SHA-256 |
| --- | --- |
| Scoped ROM | `5ea411a8d8c7aad6b64f753024af03ff383a16b85de3e5910fa992db5b2ff717` |
| Original cold A raw | `0a33e763796b983ca900677f9ec4387877e30eccdf9fa73f787a1527d0aa3cba` |
| Original cold B raw | `c5fe87dc2d6afd587b6e754818ccb82b9c7b1b50b76c5dfee3b75e4c4f069655` |
| Ares `ffa62d2b` raw | `abd7db96a89708ff370a02fd3eefdc38a6831fa1e74fef9b168fa27a12e0b683` |
| Ares `592439cc` raw | `e6ac75bae4eb4f8a87d9cdcf6de64ef29bc8fc6302c4cd3fd903304f1abe00fd` |

The scoped ROM hash names the TAS-Mini archive with the scouts,
complete packets, matched comparisons and the exact old Default replay.
[Fixture and decoder](../rsp.md#split-break-and-late-successor-observations)

### Elapsed and cursor timing for MBB1

The primary grade uses the conservative release-to-tail observation
interval and the inclusive range 122,630–122,684 Count. It retains
the anchor cursor as an independent diagnostic. The successor grade
uses the first Count stamp and the closing stamp for every active
cursor read, relative to the closing Count stamp of the tail anchor.
After aligning the address, it subtracts 11 Count per source row
from both endpoints and requires overlap with 41–56 Count. The
11-Count scale comes from the measured advance between active
cuts. The resulting limits describe the sampled CPU apertures.
The grade leaves the early delay-6 transition observational and
assigns no physical order to overlapping HALT and MI.SP brackets.

The compact profile keeps the +64 and +896 cursor bursts in both
destinations, with terminal BUSY, cursor, payload and
ACK witnesses for every visit. The primary source image is initialized
once. Each visit reinstalls the worker and DMEM mailbox, then warms
the unchanged sampler before taking the RI BANK edge. The paired
stores write the same primary tag words as the original scalar
initialization. An exhaustive comparison verified all 262,144
payload words.

Two independent cold NTSC SummerCart64 boots with an Expansion Pak
passed all 252 short and 12 long visits each. The full scope crosses
DMEM and IMEM, both visit orders, three launch phases and seven
cuts. The two boots bracket the primary observation at
122,636–122,675 and 122,636–122,673 Count. All 504 anchors read
`0x5fe780`. RI read `0x007f3634` before release and `0x007e3634`
after drain. The compact Default USB dispatch took 189.862 ms.
Warm USB replay passed #2542, #1112, #1108, #1106, #393 and #2542
again. Its #2542 dispatches took 189.759 and 176.521 ms.

| Same-ROM replay | Primary bracket (Count) | Signed miss from bound (Count) | Successor cursor reads in bounds | Signed cursor misses (Count) |
| --- | ---: | ---: | ---: | ---: |
| Ares `62f67bd8` | 122,711–122,758 | +27…+45 | 89/288 | −23…−1 |
| Mupen `df8a78dd`, paraLLEl-RSP `d810b4fc`, Angrylion `012d1c76` | 122,752–122,806 | +68…+90 | 219/288 | −11…−1 |

Both replays passed every short and long functional check and
reported both timing flags. Negative cursor errors mean an address
too far ahead for its sampled Count interval. The TAS-Mini archive
under `runs/ff4e02ad77a8829f6f140226ace90c641b8809ffbe56420a02dbbd71ecdca10e`
retains the matched signed differences, raw packets, pinned ROMs and
replay receipts.

## SRC1 incoming row cadence

[Fixture](../rsp.md#incoming-row-restarts-and-rdram-page-turns) ·
[Decoder](../../tools/check_sp_row_cadence.py)

Two cold SummerCart64 ROM-direct boots on the TAS-Mini NTSC N64
with an Expansion Pak passed #2534 parameter `1`. Both used the same
ROM, seeded EEPROM, and neutral controller receiver. Each scored
1,248 visits across two BANK ages, six CPU launch phases, two visit
orders, and the Cause-only and cursor observers. The measured
release ages were 433–438 and 1,073–1,078 Count after the upper BANK
edge stamp. RI read `007f3634` before and after all scored intervals.
The latest Cause bracket closed 2,383 Count after the lower BANK
edge stamp, before the next refresh opportunity.

These are the original-console Cause brackets for 8-byte rows,
combining both local banks and both cold boots. The no-DMA controls
were 18–27 Count.

| Rows | Packed | 1,080-byte stride | 2,048-byte stride |
| ---: | ---: | ---: | ---: |
| 33 | 323–338 | 383–398 | 443–458 |
| 97 | 900–909 | 1,082–1,097 | 1,256–1,271 |

The additional 64 rows include 0, 34, or 64 additional page changes.
The matched intervals support a 576-Count packed increment plus
roughly 3.75 Count for each changed page. Both widths show the
stride penalty. At 97 rows the IMEM 8- and 16-byte paths have the
same Cause ranges for each stride, while their Cause-only RSP BUSY
poll counts are 127 versus 115, 150 versus 147, and 179 versus 163.
All 97-row 8-byte cursor visits show 8/14/28/57 rows of progress on
the packed path, 7/13/24/48/94 at stride 1,080, and 6/11/21/41/81
at stride 2,048. The last tap follows packed completion and is
therefore present only on the two spaced paths.

Both cold mailbox rows and the compact USB Default run reported
329 Count on the retained 322–338 bound. The compact run took
142.771 ms from USB dispatch to test end. The dry control verifies
that the published MEM and DRAM cursors still show the fixed primer
endpoint when there is no RSP length offer.

Warm USB ran #1440, #1108, #2534, then #1108 again. Both #1108
holdout runs returned `MATCH`. #1440 and #2534 returned
`TIMING_MATCH`. The #2534 warm run took 136.632 ms.

On the same isolated geometry, Ares `aboth` at 36 master clocks per
row reproduced the packed slope and lost most of the extra time on
changing pages. At 45 master clocks it produced about 720 Count for
64 additional rows at every stride. Ares `aafter` charged the turn
after memory service on 8-byte rows and recovered the 8-byte slope
across the stride classes. It retained the packed slope for spaced
16-byte rows. Mupen64Plus core `2dee284a` and RSP `7a711cf3`
returned 25–33 Count with a single BUSY poll for every visit and
copied the expected payloads.

Cold scope ROM SHA-256
`a4934f931e4f6ac86a803d3e33a639ee3d8313bc6798b10834a1b981425d5ae3`.

## LRP1 long SP read overlap

Two ROM-direct NTSC SummerCart64 Expansion Pak boots passed all 96
visits each in opposite starting orders. The separate compact raw
profile passed 30 visits. The unselected Default ROM passed #2536 in
115.460 ms from USB dispatch to test end. The retained #1108 row
passed in 1,545.854 ms. The warm #2536, #1108, #2536 sequence also
passed, with #2536 taking 115.784 and 112.614 ms. All signed
comparisons had intersecting RI-relative offer apertures.

| Paired BUSY-clear contrast | Count |
| --- | ---: |
| +8 minus +128, 8 rows of 2,048 or 4,096 bytes | +17…+111 |
| +8 minus +128, 64 rows of 2,048 bytes | +463…+561 |
| +8 minus +128, 64 rows of 4,096 bytes | +498…+591 |
| Extra split cost from 8 to 64 rows, 2,048-byte width | +352…+544 |
| Extra split cost from 8 to 64 rows, 4,096-byte width | +388…+574 |
| 32 × 4,096 minus 64 × 2,048 at +8, equal bytes | −303…−208 |

The equal-byte comparison at aligned and +128 sources overlaps zero.
For each width and count, the +128-minus-aligned interval overlaps
zero in every regular BUSY pair. All 64 sparse-minus-regular BUSY
contrasts also overlap zero. The 1 MiB skip holdout brackets terminal
cursor and regular BUSY clear at 122,657–122,705 Count from the CPU
offer. Its last cursor before terminal is eight bytes short on both
boots. The 96-Count BUSY observer gives 122,595–122,704 Count.

The split penalty grows with logical row count at a fixed width.
At equal bytes and +8 it shrinks with fewer logical rows, with both
streams traversing the same source pages. The long holdout retires
at least 1,659 Count before the published 124,364.5-Count serial
estimate at this geometry. That budget requires revision. The
measurements leave the individual command, memory, and return grants
unresolved.

Installed ares `ffa62d2b` and Mupen `2dee284a` complete all 96 visits
with the expected payload and terminal state. Both miss LRP1 timing.
For the 64-row 4,096-byte arm, all three source offsets give
45,026–45,072 Count in ares and 32,738–32,785 in Mupen. Neither
resolves the console's +8 contrast. The packet archive retains
the separate opt-in #1108 context and the exact installed native lock.

The two scored ROMs, raw packets, guest build, and signed comparisons
are in `Accu64Validation/runs/d331b3695520d8ec01a51f67f8903bce00afaf2cd67d4172864511fb948e96fb/`.
The addressed request SHA-256 is
`4f2438f59bb029d7f0c967f329d9d62b7b002a732427209fc1008fec463cc3ce`.

## SCU1 source cursor and refresh

[Fixture](../rsp.md#source-cursor-and-final-word-publication) ·
[Decoder](../../tools/check_sp_row_cursor.py)

Two independent TAS-Mini cold boots per scope passed #2535 on the
NTSC N64 with an Expansion Pak, SummerCart64 ROM-direct boot, the
seeded EEPROM and neutral receiver. The cursor, terminal and refresh
scopes retained 1,128, 2,208 and 2,178 visits per boot respectively.
The Default row matched at 44 Count within 42–52. USB dispatch to
test end took 53.303 ms cold and 47.761 ms warm.

| Quiet measurement | Packed rows | Rows on different pages |
| --- | ---: | ---: |
| Cause-only BREAK bracket, Count | 43–51 | 48–55 |
| First tap cut returning the final cursor, CPU clocks of added padding | 32–34 | 32–34 |
| Final-word read width at cut 24, Count | 29–30 | 33–34 |
| First tap cut with BUSY clear after admission, CPU clocks of added padding | 52–54 | 60 |

The 8- and 16-byte quiet arms both showed this pattern. The cursor
read took 12–15 Count over its dense sweep. At cut 12 it returned the
start of the active descriptor, followed by the start of the second
row and then the final address. The first admission cut also exposed
a brief BUSY+FULL state in some phases. The terminal state always
cleared both bits. The last-word read could wait for DMEM, even at an
opening where the word was unavailable. Its closing stamp bounds
when the word was visible to that read.

The 8-byte refresh scope compared BANK ages 2,860 and 2,892, then
confirmed return to the quiet behavior at age 2,952. These are
programmed ages before the common launch path. At age 2,892 the
Cause-only bracket was 84–91 Count packed and 80–96 Count on different
pages. The no-offer reference remained 21–28 Count. At matched cut
24 the local read grew from 30 to 68–70 Count packed and from 33–34
to 68–70 Count on different pages. At cut 44 the CPU reached the
cursor read at 24–25 Count after release. The control reported the
final cursor, and the delayed visit reported the source or next-row
address. The longer refresh sweep first saw the final cursor at cuts
104–120, with BUSY still set in the separate matched status visits.
The first sampled clear BUSY cut was 136–160.

The page turn extended completion without a measured shift in the
final cursor cut. Refresh shifted the cursor itself while the
no-offer reference stayed fixed. The measurements constrain the
cursor to advance before BUSY drops and to respond to delayed
memory service. The CPU access brackets leave command acceptance
and RAM admission unresolved at subcycle resolution. The mixed
refresh ages retain the observed transitions without scoring the
choice of branch at the boundary.

The three pinned Mupen variants and Ares `aret` match the quiet
Cause-only bands but miss some cursor plateaus in the final scope.
The 8-byte final-cursor cut is 36–38 for Mupen `mcmd` and
`mgrant` in both layouts. The local-delivery trial `mret` first
shows it at 40–42 packed and 48–50 with a page turn. Ares `aret`
first shows it at 34 packed and 42 with a page turn. The rebuilt
Mupen components match the archived binary hashes. The Ares final
run used the same source tree with a different executable hash.
The earlier scout used the exact archived Ares executable as well.

At refresh age 2,892, Ares preserved a pre-final packed cursor at
cut 44 and stretched the packed final-word read to 67 Count.
The three Mupen variants returned the packed final cursor at that
cut with four BUSY polls in the cursor arm, even though their
Cause-only and local-word arms showed a refresh delay. The native
cursor and local-word arms exercised different collision outcomes.

The unchanged #2534 parameter 1 passed on its independently archived
ROM. The unchanged #1108 Default case passed before and after #2535
on the candidate. The candidate never depends on the #2534 branch.

| Scope | ROM SHA-256 |
| --- | --- |
| Cursor | `4416f625680d14bb3f9101769c3ed47741643ce3cb20dbb33641f757c676c63c` |
| Final word and BUSY | `35a092840f0c7522bb0bf0330edbdb30fc590689ec924256d1c3dc2c3657d3e3` |
| Refresh | `517c4252f8defbd140ce606be5f5a1561d6557c4039022af75edfbd94b2affac` |

## SRR1 register replies during halted SP DMA

[Fixture](../rsp.md#cpu-register-replies-during-halted-sp-dma) ·
[Decoder](../../tools/check_sp_register_reply.py)

Two independent cold direct boots per scope passed #2538 on TAS-Mini
with the NTSC console, Expansion Pak, SummerCart64, seeded EEPROM and
neutral receiver. Each train scope retained 288 visits across six
release phases and two train openings. Each terminal scope retained
576 visits across two release phases and both train openings. The
release started 433–437 Count after the upper BANK-edge stamp. Its
bracket was 1–2 Count wide and RI read `0x007f3634` before and after
every long train visit.

| CPU read | Dry width, Count | Width during DMA, Count |
| --- | ---: | ---: |
| SP_STATUS | 13–14 | 13–16 |
| SP_DRAM_ADDR | 13–14 | 13–16 |
| MI_INTR | 8–9 | 8–9 |

The fast and sparse trains covered the same 192-Count span with
nine and three reads. Every active STATUS visit still showed BUSY
through the last train read. The common terminal polling brackets
were 337–374 Count incoming and 316–353 outgoing. Every matched
train-minus-parked bracket from this observer included zero.

The terminal sweep moves the first STATUS read in four-Count steps
and independently stages the same DMA and train for each cut. Both
cold runs gave the same first-clear cut pattern. The incoming
parked cut was 350 Count. STATUS and DRAM_ADDR kept that cut in all
eight matched settings. MI_INTR kept it in six and moved it four Count
later in two. The outgoing parked cut was 328 or 332 Count. Each
outgoing train moved it by at most one step in either direction.
This bounds the change in the **sampled first-clear cut** at the
sweep resolution. The read itself has a nonzero aperture. The
measurements leave the internal reply path and finer changes in
completion unresolved.

The opt-in CPU-row and pipelined-SP emulator variants reproduce
wider incoming register apertures. The Ares `ap` and Mupen `mp`
variants both reach 25 Count on the incoming SP reads. Their `ac`
and `mc` register-grant variants narrow those to 12–13 and 14–16
Count respectively. Ares MI_INTR still reaches 21 Count. Mupen
`mc` still completes outgoing DMA later than the original console,
so the register aperture improvement is independent of that
remaining tail discrepancy.

The archived #2536 scope passed independently on its original ROM.
Its original last-active register apertures reproduce the 12–15
Count range in both archived boots. The early SRR1 scouts exposed
a signedness error that elided the guard and payload loops. All
scored ROMs seed and verify both payloads and both guard ranges.

| Scope | ROM SHA-256 |
| --- | --- |
| Train | `ec231f247e3d7a3f4304c5042d7d2c7c92e359d4eedb0a63576a5f7daeee9485` |
| First completion read | `860b0945f472256d652348bbba444a0372f1207a3d4a8408f9855f7fe05c1aff` |

## LRP1 fixed-width skip matrix

Two ROM-direct NTSC SummerCart64 Expansion Pak boots passed all 84
visits each. Parameters 3 and 4 reverse the initial geometry order.
Both use 4,096-byte rows, a fixed RDRAM source of `0x400000` and
DMEM offset `0x3f0`. Each geometry has two visits per observer.
The legacy parameter 1 scope passed all 96 visits, the compact
Default row passed in 115.664 ms, and the warm #1108, #2536, #1108
sequence passed.

| Skip (bytes) | Regular BUSY minus packed, 64 rows (Count) | Regular BUSY minus packed, 256 rows (Count) |
| ---: | ---: | ---: |
| 8 | +305…+400 | +1,363…+1,455 |
| 128 | −14…+79 | +18…+112 |
| 2,048 | −47…+47 | −46…+47 |
| 3,968 | +179…+271 | +850…+943 |
| 4,080 | +498…+590 | +2,225…+2,320 |
| 4,088 | +529…+655 | +2,353…+2,447 |

Every paired contrast uses intersecting RI-relative offer apertures.
Skips 128 and 3,968 both keep 128-byte row alignment. Moving from
128 to 3,968 adds 147–238 Count at 64 rows and 784–878 at 256
rows. Skips 8 and 4,088 traverse the same alignment cycle in
opposite directions. Moving from 8 to 4,088 adds 176–303 Count at
64 rows and 944–1,038 at 256 rows. Under the row-restart parcel
model, these two comparisons each hold the number of page clips
constant while increasing page changes. The counts describe the
address stream and leave individual bus grants unresolved.

The 256-row skip-4,088 holdout again brackets regular BUSY clear
at 122,657–122,705 Count and has eight bytes left at the last
active cursor. Its 96-Count BUSY observer gives 122,595–122,704
Count. For skip 4,080 at 64 rows, the regular cursor schedule
leaves 144 bytes at the last active sample in both boots. The
second visit shifts the schedule by 16 Count and leaves 16 bytes.
At 256 rows both unshifted visits leave 16 bytes. The shifted
visits leave 144 and 16 bytes with overlapping completion brackets.
The exact last-active distance for skip 4,080 is diagnostic.

Rebuilds of the ares `a5fe1279` and Mupen `c874935d` trials
reproduced all six archived skip-4,088 observation brackets and
cursor distances. Both complete all 84 new visits with the
expected payload and terminal state. Both miss timing. At 256
rows their regular BUSY brackets lead the original console by
176–302 Count at skip 4,088 and by 207–302 Count at skip zero.
The lead persists in the packed, aligned arm. The rebuilt ares
executables have different hashes from the archived build.

The scored scope ROM hashes are
`6fdc48d5918ec599ecc6d94a054e744f1fe98a196cdba510254468970e6abc3c`
and `370537430458c3bb6d9b83c52a0fdddfd8990e76810e87e0d7d68ffc759bc282`,
built with libdragon `e356bf3f56f7` and an empty exclusion list.
The first hash identifies the archive under `Accu64Validation/runs/`.
The addressed request SHA-256 is
`11ff7662571197b129733f4be0fd327be609437fc0cb63c67c6d65c80a3e94c6`.

## LRP1 independent cursor and BUSY timing

The two calibration scopes use the same fixed CPU sampler and
RI BANK launch as LRP1. For each 256-row geometry the regular
BUSY and terminal cursor each run on a 32-Count grid, with the
second visit starting 16 Count later. The signed comparisons
continue to include the 96-Count BUSY observer. Both starting
orders retain the original visit as well as the shifted visit.
[Fixture and decoder](../rsp.md#fixed-width-skip-matrix)

The table gives the envelope of the two hardware intersections
for each observer. Each intersection uses the two sampling
schedules with intersecting RI-relative offer apertures.
The ROM reference adds six Count on each side for observed
launch and sample variation. Each subsequent visit compares
its own enclosing duration bracket against that reference
using interval overlap. The existing geometry and sparse
contrasts retain their bounds.

| 256-row skip (bytes) | Regular BUSY enclosure (Count) | Terminal cursor enclosure (Count) |
| ---: | ---: | ---: |
| 0 | 120,275–120,305 | 120,243–120,274 |
| 8 | 121,682–121,713 | 121,667–121,697 |
| 128 | 120,338–120,369 | 120,307–120,338 |
| 2,048 | 120,275–120,304 | 120,243–120,274 |
| 3,968 | 121,171–121,201 | 121,139–121,170 |
| 4,080 | 122,545–122,578 | 122,515–122,560 |
| 4,088 | 122,675–122,705 | 122,659–122,690 |

Skip 4,080 exercised both 16 and 144 bytes remaining at the
last active cursor. The elapsed reference covers both observed
enclosures. The exact last cursor stays diagnostic. The
unshifted skip-4,088 visit still observes the original eight
bytes remaining. The shifted visit can observe an earlier
cursor value on the same geometry.

The compact and legacy 64-wide-row cursor uses the same
half-period cut. The compact scout encloses the aligned and
`+128` transitions at 30,034–30,066 Count and the `+8`
transition at 30,578–30,610. The legacy 1 MiB cursor shares
the skip-4,088 reference with its original sample schedule.
LRP1 version 3 records each applied reference and signed miss.

Both scored skip orders pass 84 visits. Both legacy orders
pass 96 visits, and the compact cold scope passes 30. The
unselected Default row passes in 114.334 ms from USB dispatch
to the test-end marker. A warm sequence passes the compact row
and both skip orders between the two #1108 holdouts.

The sealed ares `62f67bd8` replay has 16 cursor misses and
one BUSY miss over the two scored scope ROMs. The cursor
misses are 10–28 Count late and include both schedules
for packed, skip 2,048 and skip 3,968. The absolute BUSY
miss is 13 Count late at skip 3,968. The sealed Mupen
`df8a78dd` replay with paraLLEl-RSP `d810b4fc` and
Angrylion `012d1c76` passes both orders. Both engines
complete all 168 visits with clean payload and terminal
checks. Both engines also pass the 30 compact visits and the
96 parameter-1 legacy visits with the refined cursor bands.

The scored skip ROMs have SHA-256
`b4e916dbf93e823e5fd8ae368d8f462010e38c797045858b4896ef2f6aa1cd90`
and `235b050cb67613a3baa10f8fb0f48c35feeec31a86d1917f6e79b0cb6dd3f232`,
with libdragon `e356bf3f56f7` and an empty exclusion list.
The first hash identifies the scoped archive under
`Accu64Validation/runs/`. The archived request SHA-256 is
`b900e4951b0907e236a9fa04c6884cf9136cd8ce0b130dc03769ebee2b27dc6c`.

## SP half-packet BUSY and CPU service

[LRP1 #2536/5](../rsp.md#idle-terminal-busy-around-a-half-packet) and
[BBS1 #2840/3](../rsp.md#cpu-service-around-an-sp-half-packet) passed
on independent direct-SC64 NTSC Expansion Pak cold boots. Both scopes
also passed twice on the same warm boot, before and after the #2536
skip matrix and #2840 geometry holdouts. Both Default rows and both
holdouts passed.

The quiet BUSY intervals spanned 30,297–30,352 Count. Every signed
neighbor interval contained zero, with endpoints from −47 to +49
Count. The offer apertures overlapped after the same rising RI BANK
edge, and all retained pre-launch and post-completion RI words were
`0x007f3634`. These measurements did not resolve a BUSY minimum or
maximum at +64.

An earlier reverse visit at +16 Count put the +72 first clear poll
one period later than +64. Its BUSY interval was 30,321–30,369 Count,
overlapping the +64 interval of 30,291–30,338. Shifting the reverse
poll aperture to +24 Count put all three arms' clear observations
in the same sampling slot on the qualified cold and warm runs.
The signed verdict uses interval overlap at both poll apertures.

| Extra CPU clocks | CPU loads | SP payload bracket envelope | Matched neighbor-minus-anchor loads | Matched SP difference |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 391–392 | 49,024–49,664 B | −1 to +1 | −512 to +512 B |
| 1 | 266–267 | 66,688–67,200 B | −1 to +1 | −512 to +512 B |
| 2 | 266–267 | 66,688–67,200 B | −1 to +1 | −512 to +512 B |

Both guarded DPC phases and RI BANK states were represented in BBS1.
All neighbor comparisons had a +64 control with the same RI endpoint
words and overlapping VI-relative opening intervals. The quiet and
CPU-active ROM SHA-256 values are
`1f20ef3cde174b6cb641636440fcf4e93bf2b0d5c09089b6fc3bfbb7343ca05e`
and `7db1faf1ccf1eafabce6ce81693f5fcfe7790a222431f3ca683e07ff73684472`.

## BBS1 fixed CPU-load prefixes

Two independent NTSC direct SummerCart64 cold boots of
`2fca9f00c06dde6bb4e0519f5a63db168ae49d52e3648bc67ebf11ce9990a6f7`
and two warm runs passed all 1,296 visits each for #2840 parameter 4.
The same warm session passed the base #2840 scope, its parameters 2
and 3, and #2536 parameter 5. Each prefix sweep took about 21.8 s from
USB dispatch through test end.

The common load PC is `0x801ea27c` and the uncached ring starts at
physical `0x626e40`. Both phases use the guarded DPC origin, the
520→522 VI crossing, the SP offer bracket, and the verified Count
triplet at the loop opening. Active CPU openings across the four
prefix sweeps fall in the enclosing 367–401 Count VI-relative band.
Both RI BANK endpoint states and raw pre/post SP cursor brackets
are retained for every timing arm. The parked control takes 25 Count
for its first load and 786–813 Count for 36, depending on spacing
and phase.

The table pools both phases and both traversal orders of the
qualified cold and warm packets. These pairs have identical
pre-loop cursor brackets, equal RI endpoints and overlapping
VI-relative opening brackets.

| Contrast | 18 loads | 36 loads |
| --- | ---: | ---: |
| Aligned minus +64 at one or two extra clocks | +7…+21 Count | +14…+36 Count |
| Two minus one extra clock at +64 | −1…+2 Count | −2…+3 Count |

At +64, the post-prefix cursor bracket straddles `0x650000` after
two loads and is at or past it after three. With equal starting
brackets the two-minus-one contrast stays within ±3 Count through
those cuts. Adjacent prefix comparisons in the raw analysis require
the same observed starting cursor. They record the actual timing
of independent visits and retain the matching RI words.

The initial scored ROM retained all guards and absolute timing
checks. Its paired bounds rejected one cold run and two warm
runs. The cold 36-load spacing miss paired distinct overlapping
opening cursors. The cold 18-load alignment miss and warm
36-load alignment miss had identical starting brackets and
different ending progress. The final score allows the measured
aligned-minus-+64 displacement spread, with an additional eight
Count for distinct overlapping starting cursor brackets. Both
starting cursor classes remain visible in the reported comparisons.


## SOP2 exact SP release phase

[The #2856 SOP2 scopes](../rsp.md#sop2-exact-cpu-release-phase)
use the shared guarded DPC origin and measure the closing half
of the last new-BANK read and the release half using Count triplets.
The fixed release PC is `0x80216794`. Both traversal orders cover
all six CPU issue phases for each BANK direction, at +8 with
zero through three extra RSP runway slots and at +10 with zero
or one. The source at `0x1e0000`, DMEM destination at `0x380`,
and the DRAM address and length writes at IMEM `0x448` and
`0x44c` stay fixed.

Twelve Cause reads at two CPU clocks apart enclose the first
observed SP interrupt assertion. The ROM compares each tap and
dry arm against its same-phase active marker. It also checks
release-to-BANK bracket overlap, BUSY at slot 24, and the final
payload, guards, addresses and interrupt state. BANK brackets
come from the pre-release and post-halt RI reads.

A provisional ROM graded every slot-24 read as new. The reverse
cold traversal found one old read at +8, pad zero, BANK 0 and
CPU phase 1. The closest passing scout controls returned
`0xff8` and released three CPU clocks later relative to the
last new-BANK read. The Cause window was 1,064–1,068 quarter
Count in all three samples, and their BANK-relative release
windows intersected. The old read kept a clean payload and
terminal state. The final grade checks old at slot 12, new at
slots 25 and 28, and new at slot 24 in the later +10, pad-one
control. SOP1 retains its established checks.

Both final direct SummerCart64 NTSC Expansion Pak boots passed
all 792 visits. The release-to-BANK intervals were 92–132
quarter Count wide for BANK 0 and 88–132 for BANK 1. Every
release bracket overlapped its active control's bracket and
all matched Cause apertures were identical. The apertures were
1,068–1,072 quarter Count after issue in phases 2 and 5 and
1,064–1,068 in phases 0, 1, 3 and 4.

The final forward boot again read old at slot 24 in two +8,
pad-zero cells. Both used BANK 1 with no added CPU launch delay,
in phases 1 and 4. At +8, the slot-20 new-length observations
across the two boots rose from 2 of 24 at pad zero to 7, 13 and
20 of 24 at pads one through three. These counts describe the
crossover. Each scored visit independently satisfied its checks.

With +8, BANK 1 and phase 3 in the forward scope, adding one
RSP runway slot changed both slots 22 and 23 from `0` to `0xff8`
at a measured two-clock CPU launch delay in all four visits.
The reverse scope used a mix of two- and five-clock delays in
that comparison and already read `0xff8` at slot 22 with no extra
runway. The paired observations with one additional CPU clock
and the same BANK-read half did not show a joint change at
adjacent taps. The independent BANK intervals still span the
crossover, so the ROM grades the measured flanks and keeps the
inner cuts as observations.

The #2856 compact and reciprocal SOP1 scopes passed 168, 1,026
and 1,026 visits. All 252 slot-24 reads returned `0xff8`.
The unselected #2856 Default row passed in 167.943 ms from USB
dispatch to the test-end marker. The #2494 holdouts passed 180,
960 and 960 visits at parameters 0, 1 and 2. Each reported a
20-Count timing value in its existing 13–25 Count band.

Native ares `1875ec6e` passed all 792 forward SOP2 visits. It had
three old slot-24 reads at +8, pad zero and no added CPU launch
delay. The original-console receipts and native comparison are in
`Accu64Validation/runs/sp-rdlen-precise-release-d6a3be068786-scoped`.

The forward and reverse scope ROM SHA-256 hashes are
`b08129d092ac5461b70aecde2d2eae7ea9cd09e2d10a431e2103cd708b046b36`
and `06044d1bea04156b5609504ed23a860270038b0634ec1163c43687f099fd667e`.
The addressed request SHA-256 is
`d6a3be068786fe63a699b83ca05eda5f44ab8b36ac77fda8c6f1235ed9fa01af`.

## SOP1 fixed-PC Default retirement flanks

On the original NTSC Expansion Pak console, the unchanged #2856
compact passed 168 visits and took 171.395 ms in the USB menu
preflight. Both disputed +8 pad-zero slot-24 reads returned
`0xff8`. Two calibration boots of the controlled SOP1 worker
read old at that tap with CPU phase 1, BANK 0 and no extra
launch clocks. The release was 5,539 CPU clocks after the last
new-BANK read. A three-clock-later visit in the same phase and
BANK read new with the same coarse Cause aperture of
1,056–1,072 quarter Count. The old SOP1 cut scorer rejects the
earlier physical result.

The calibrated dense observer also read new at the earlier
5,539-clock lead in that phase and BANK. Its release-to-BANK and
Cause apertures overlapped the coarse zero. The final reverse
sweep found more old +8 slot-24 values with that lead, in
phase 1 with the coarse observer and phase 4 with the dense
observer, both at BANK 1. The exact internal retirement cut
and its relation to refresh remain unresolved.

The final ROM passed all 180 visits in each compact order
and all 768 visits in each full order. The unselected #2856
Default row passed in 194.048 ms from USB command to test end.
Every order covers all six CPU issue phases and both BANK
polarities. Default uses the original Cause grid and checks
old through slot 23 at +5, new at slot 25 at +8, and new at
slots 22 and 24 at +10 with pad one. The full scope also
checks the marker using the dense two-clock Cause aperture.
At +8, the ROM retains both valid slot-24 words as telemetry.

The ROM replay rejects wrong phase at each visit, misplaced
markers in both observer modes, and early or late length
values at the scored flanks. It also rejects a stale DMA
cursor, corrupt payload or guard, and a retained IRQ after
acknowledgement. Both pinned native builds read old at the
same three compact new flanks. Physical controls with matching
phase, BANK, release lead and Cause aperture read `0xff8`
at all three. The TAS-Mini validation archive
`sop1-phase-complete-default-550d069cd67e-scoped` retains the
raw capture matrix, selected ROMs and scorer replay.

## SMP1 isolated SP interrupt marker

Two additional direct SummerCart64 NTSC Expansion Pak boots
passed all 792 #2856 SOP2 visits in each order with the new
absolute grade. The 144 active controls reproduce the earlier
apertures exactly. Regrading the retained ares `1875ec6e`
packet under the same score gives 0 of 72 matches.

The two independent SMP1 boots passed all 612 visits in each
order, with 576 active and 36 dry visits per boot. Both recover
the same one-CPU-clock Cause.IP2 aperture at every combination
of release phase, SP NOP count and BANK direction. The table
gives the lower endpoint in quarter Count after the CPU release
store issues. Add two for the upper endpoint.

| CPU release phase | 0 NOP | 1 NOP | 2 NOPs | 3 NOPs | 4 NOPs | 5 NOPs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 and 3 | 1066 | 1068 | 1072 | 1074 | 1078 | 1080 |
| 1 and 4 | 1066 | 1070 | 1072 | 1076 | 1078 | 1082 |
| 2 and 5 | 1068 | 1070 | 1074 | 1076 | 1080 | 1082 |

Every MI visibility aperture is identical across the two
traversals. The last old opening to first new return is
38–40 quarter Count wide and contains the corresponding Cause
aperture. At phase 0 with no added NOP the MI aperture is
1,032–1,072 and the Cause aperture is 1,066–1,068. This
resolution leaves the precise MI-to-Cause delay unresolved.
Terminal DMA cursors, length words, memory guards and interrupt
acknowledgements pass in both orders.

SOP2 and SMP1 retain the release store at `0x80216794`.
The exact ROMs, seed, original raw records, decoded phase
comparisons and cold boot receipts are in
`Accu64Validation/runs/sop2-absolute-marker-phase-76c3807cde7f-scoped`.
The addressed request SHA-256 is
`76c3807cde7f5361ee003071b10eeb04f6cb1816216edffac69529bfccbb8781`.

## SMF1 fine MI read aperture

The four direct SummerCart64 NTSC Expansion Pak boots cover
both traversal orders for both RSP marker polarities. Each
profile grades 528 visits, comprising 48 phase, slot and BANK
cells with two Cause parities and nine MI reads per cell. The
observed CPU release PC remains `0x80216794`. The falling
Cause and MI words invert their interrupt bits at the same
phase as the rising words. Both polarities settle and ACK
with unchanged DMA addresses, lengths and DMEM guards.

All timings below use quarter Count from the release store.
Taking the upper edge of the independent one-CPU-clock
Cause aperture as the reference, the last old MI read issues
at −26 and the first new read at −24 in every cell. The latest
old dependent return stamp is at either 0 or +2, and the
earliest new dependent return stamp is always at +4. Across
all nine taps, the issue-to-dependent-return interval is 26
quarter Count at DPC-relative LW issue phase 2 modulo 3 and
28 in phases 0 and 1.

| Release phase modulo 3 | First changed MI tap, even pad | First changed MI tap, odd pad |
| --- | ---: | ---: |
| 0 | 5 | 4 |
| 1 | 4 | 5 |
| 2 | 5 | 4 |

Tap indices start at zero. Moving the marker two RSP words
later moves the transition six quarter Count later with the
same tap classification. The cut predicts all 576 matching
active taps from the older reciprocal SMP1 captures. The
same-build compact SOP1, absolute SOP2 and coarse SMP1
controls are captured independently.

The measurements constrain what a read reports at a known
issue and return phase. A fixed issue-relative threshold and
a return-relative threshold between +2 and +4 both fit this
geometry. The interval still permits an RCP-aligned internal
latch. The guest scores the measured pattern and return
times directly.

The exact ROMs, seed, source commit and raw packets are in
`Accu64Validation/runs/sp-mi-fine-latch-799350d0c93f-scoped`.
The addressed request SHA-256 is
`799350d0c93fc8d848c990a3ee8366c7737ae6f3fec8b8bd1c5cec71226511ef`.

## SRI1 projected BANK edge

Both direct SummerCart64 NTSC Expansion Pak boots passed all 744
visits in opposite orders. The submitted ROMs used #2856 parameters
7 and 8. The integrated SRI1 scopes use `0x0b` and `0x0c`.
The [SRI1 fixture](../rsp.md#sri1-sp-word-return-at-a-projected-bank-edge)
uses the shared DPC origin, Count triplets at the fixed release PC
`0x80216794`, and terminal Cause polling. The compact path retains
SOP1's existing relative grade. Each active SRI1 marker closed at
1,068 quarter Count for phases 1 and 4, or 1,072 for phase 2.

The conservative BANK projection spans 68–74 master ticks at
forward RD_LEN visits and 69–73 in reverse. The full sweeps have
maximum bounds of 78 and 75 ticks, respectively. A single
oscillator fit per boot accounts for all 1,059 withheld BANK
constraints in each capture. The two fitted rate ranges overlap
at 11,916.739–11,916.756 master ticks per opportunity. A first
scout stopped when a timed RI load missed the target flip. The
neighbors showed that the first observed flip could arrive two
or three periods after the last pre-read flip. The final fit
unwraps those actual ordinals and retains the neighbors. Six
strobe visits per boot omit the missed target edge. Every SP
visit retained a target BANK change.

The independent RI-only reads also fit the
[RI own-return strobe model](../refresh.md#return-timing-of-one-register-load-at-a-bank-opportunity)
at the same clock rate. Five forward and four reverse rate
candidates passed both the training and withheld strobe checks.
The visible cutoff spans at most 11 master ticks. With the Cause
aperture and known slot offsets, each RD_LEN tap spans 8–14 ticks
on the marker-relative cutoff scale. The causal bounds relative
to the raw BANK projection still span 116–126 ticks. Those bounds
retain the uncertainty in release and marker propagation. The
internal refresh grant and instantaneous latch time remain
unresolved.

The forward ROM graded 32 old and 99 new RD_LEN observations.
The reverse ROM graded 35 old and 94 new. Each check passed in
both BANK directions. The 205 forward and 207 reverse observations
between the flanks remain in the packets with their full bounds.
For pad zero, CPU phase 1 and BANK 1, slot 25 read `0` at +6
and `0xff8` at +8, +10 and +14 in both boots. The +6 and +14
marker-relative tap intervals were 160–168 and 195–207 ticks
in the forward boot, and 160–174 and 199–209 in reverse.
Changing the release setting with the offer-to-tap distance
fixed changes visibility. With +8, pad zero, phase 2 and BANK 1,
slot 20 was old and slot 22 was new in both boots. All 192
matched BUSY reads were asserted and all 192 intermediate DMEM
reads still held the guard at slots 20 and 28. The active
transfer nevertheless reached the expected terminal payload.

The unselected #2856 Default row passed in 157.638 ms from USB
dispatch to test end. The #2856 /0, /3 and /4 holdouts passed 168,
792 and 792 visits. The #2494 /0, /1 and /2 holdouts passed 180,
960 and 960 visits and each returned 20 Count in the existing
13–25 Count band.

The raw packets, exact ROMs, seed, receipts and independent fit
checks are in
`Accu64Validation/runs/sp-return-refresh-intersection-e03eb74b9993-scoped`.
The forward scope ROM SHA-256 is
`c3e4bdf9e5a30c790acdee8215a71580512134de929a9b6090856960e2a89170`
and the reverse scope ROM SHA-256 is
`288e837167172c2b74f4e440d74622a3e25f0fe3c8b84092756f7d3c8ac8f803`.
The addressed request SHA-256 is
`e03eb74b99936d099b2aa1c2a23451cb7a677f5330c75e574ebd335e900d8de8`.

## SRL1 same-launch length bracket

[SRL1](../rsp.md#srl1-same-launch-length-bracket-at-8-count) passed all
432 visits in each order on independent NTSC Expansion Pak direct boots.
The RI-only strobe fit with withheld BANK observations bounded the
largest projected cutoff intervals to 7 and 9 master ticks. The dry
markers matched the active NOP markers. The dense train moved the
marker 12–16 master ticks later, and the even and odd trains moved it
4–12 ticks later in both orders. All trains started with old RD_LEN,
changed monotonically and ended with the terminal value.

For source `0x1e0000`, BANK direction 0, CPU issue phase 1 and one extra
offer slot, the dense train's first new reading occurred at nominal
release-relative slot 22 in both orders. The dense train's projected CPU
release overlapped the matched NOP control in both boots and the marker
moved by 12 master ticks in each. Its causal length-edge interval was
`(121, 188]` in the forward boot and `(118, 188]` in reverse, in master
ticks relative to the RI own-return cutoff. The even train first read
new at slots 22 and 24, with disjoint projected CPU release intervals
of `[-766, -761]` and `[-776, -770]`. Nominally identical openings can
land at different points on the refresh clock. The independently
observed train delay also prevents using the nearest tap slot as a
timestamp for an isolated read.

The original SRI1 and SPS1 orders each passed all 744 visits per
selector. The unselected compact #2856 row passed at 169.398 ms from
USB dispatch to test end. The scoped receipt is archived under
`sp-length-bracket-at-projected-bank-a7c577b579ab-scoped`.

The replayed archived SWB1 packets show a719 missing all four +8
slot-24 length checks in forward order and a724 missing all four in
reverse order. Both m719 and m725 missed two in forward and zero in
reverse. Both SRI1 orders passed on all four archived components. On
the new SRL1 ROMs, a724 and m725 passed both orders and showed marker
displacement of 12 ticks for dense taps and 4–8 ticks for spaced taps.
Interior slot and state differences remain in the packets.

## SRP1 SP length observation prefix

[SRP1](../rsp.md#srp1-length-observation-prefix-cost) passed all
624 visits in each order on separate direct NTSC Expansion Pak
boots. Each order includes 120 independent RI strobes and gives
600 paired contrasts from 504 SP visits. The scratch worker checks
the DPC-relative release at `0x80216794`, and all SP visits retain
the intended BANK event. The strobe cutoff intervals reach at most
12 master ticks in the forward order and 9 in reverse.

With the target absent, the tested prefixes close the marker in
the same Cause poll as their controls. Adding the target after
two adjacent reads delays the marker by 4–12 master ticks with
DMA enabled. Changing the prefix to SP_STATUS preserves that
phase-specific band. The no-DMA slot-22 pair gives delays of
8, 4 and 8 ticks in phases 1, 2 and 4. Every active train brackets
the old and terminal length with slots 12 and 40.

In reverse order at source `0x1e0000`, pad 0, phase 4 and BANK 1,
the SP_STATUS prefix reads `0xff8` at target slot 22 and the
RD_LEN prefix reads `0`. Both close at +8 master ticks relative
to the NOP marker. Their cutoff brackets are `[-781, -774]` and
`[-782, -775]`. The target issue times remain unresolved.
The sealed `a734` and `m735` SRL1 regrade reproduces the
archived difference at slot 22. The SRL1 reciprocal holdouts,
compact `/0` and normal #2856 dispatch pass. Five compact RD_LEN
reads differ from the archive within the existing old/new overlap.
Both captures pass their in-ROM bounds.

The addressed request SHA-256 is
`a6ec96f8b49aeee62e19ce59daa0e48a528b01b6ec5ead66c2ee94ce3fb6f464`.
[Scoped ROMs, raw packets and paired timing](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-length-prefix-cost-a6ec96f8b49a-scoped/README.md>)

## SPS1 SP local word and BUSY clearance

The [SPS1 fixture](../rsp.md#sps1-sp-local-word-and-busy-clearance)
passed all 744 visits in each direction at #2856 /13 and /14
on original NTSC hardware with an Expansion Pak and SummerCart64
direct boot. Each run included 120 independent RI strobes, 80
controls, and 544 single DMEM or BUSY samples. The fixed active,
dry and already-new RD_LEN controls closed their Cause apertures
at 1,164 master ticks in DPC phase 1 and 1,168 in phase 2.
The precise launch and the local taps retain the SRI1
`CLEAR_HALT` PC `0x80216794`.

The independent BANK clock fits all 1,060 withheld constraints
in the forward boot and all 1,059 in reverse. The fitted ranges
overlap at 11,916.734–11,916.751 master ticks per opportunity.
Six isolated RI reads per run had a missed target flip. Their
neighbors remain in the fit, and all SP visits retained the
target BANK event. The conservative BANK intervals at the
graded and ambiguous taps span 65–75 master ticks. The causal
offer and tap brackets retain launch and propagation uncertainty,
with tap widths of 115–127 ticks. The separate strobe cutoff spans
at most 11 ticks across the two captures. The untapped-marker
projection used for grading spans 11–18 ticks at the taps after
including one extra Cause step for the tap's effect on the marker.
The packets keep both projections and both Count poll endpoints.

The reciprocal scouts placed the dense sweeps. They also showed
that some late word or BUSY taps move the phase-1 fixed Cause
marker one poll later. The grade uses the independent untapped
marker and includes that shift across every graded aperture.
The original source scores early up to tick 240 and late from
274. The alternate source uses ticks 220 and 258. The complete
tap interval must fit the applicable flank.

| Scope | DMEM old / new / ambiguous | BUSY set / clear / ambiguous |
| --- | ---: | ---: |
| /13 forward | 29 / 35 / 208 | 34 / 33 / 205 |
| /14 reverse | 32 / 34 / 206 | 30 / 35 / 207 |

The alternate source cleared BUSY earlier at −8, DPC phase 2,
BANK 1. The forward alternate sample was clear at 231–244 ticks
and the original source was still busy at 249–262. In reverse
those intervals were 232–247 and 249–264. At +8, phase 1, BANK 1,
the alternate source's first word was visible at 227–242 ticks
while the original still held the guard at 243–257. The reverse
intervals were 231–243 and 245–258. Each comparison matches
offset, BANK and CPU phase on the independent cutoff scale. These
witnesses establish a source-dependent difference in both public
observations. The local-word and BUSY intervals can overlap
within a source, leaving their exact ordering and the internal
RDRAM eligibility and arrival times unresolved.

For the alternate source, the separate active-minus-dry retirement
Cause close was 44–48 Count at −8 and 32–36 at +8. The original
source was 48–56 and 36–40 Count. All fit the unchanged SWB1
bands. At −8 and phase 2 with BANK 1 the two full Cause apertures
relative to the strobe constrain the alternate-source excess to
164–220 master ticks forward and 162–221 reverse. The earlier
matched SWB1 receipts gave 48 Count at −8 on the alternate source.
The retained m263 capture gives 56 Count there despite passing the
SRI1 early-latch score. The new hardware taps give independent
local observations for further comparison with that emulator.

The unselected #2856 Default row passed in 170.212 ms from USB
dispatch to test end. SRI1 /11 and /12 each passed all 744
holdout visits. SWB1 #2494 /1 and /2 each passed all 960 holdout
visits and returned 20 Count in the existing 13–25 Count band.

The scope ROMs, raw packets, independent fit checks and prior
emulator comparison are in
`Accu64Validation/runs/sp-strobe-payload-service-288b48fbfb46-scoped`.
The /13 and /14 ROM SHA-256 hashes are
`c4594cdfb94d175aec77ae32365c1c806d9210a3483233f3599895329ca26f34`
and `edaea92f7ce74d6b620d8d73be114869271fe1e54b05b9397389f1e46ff3f36f`.
The addressed request SHA-256 is
`288b48fbfb46488cc3bfacb5054191bdb253b749c820d54094d20288d4913e36`.

## SMI1 common SP signal and interrupt marker

SMI1 holds the CPU release at `0x80216794` and the MMIO LW
at `0x80216990`. The two RSP marker slots are `0x550` and
`0x554`. The RSP stays active until the terminal PC
`0x614`. Each order traverses six DPC-relative release phases
and both RI BANK directions. The guarded release brackets
retain the BANK closing Count half and the exact CPU issue
phase. The new selectors leave the Default path unchanged.

The scout used the same initial sweep for both registers.
MI matched SMF1, and every SP_STATUS tap already saw the new
value. Moving the status probe ten CPU clocks earlier in the
next scout caught both sides of the transition. The earlier
unmasked rising and masked falling scouts agree on the
readback cutoffs.

Subtract the release phase modulo three and three master
ticks per additional RSP word from each timestamp. The
extrema across the interleaved issue phases give the
following normalized thresholds. The last-old and first-new
columns summarize matched groups with different issue
parities.

| Register | Latest old issue | Earliest new issue | Latest old dependent return | Earliest new dependent return |
| --- | ---: | ---: | ---: | ---: |
| MI_INTR | 1042 | 1043 | 1069 | 1071 |
| SP_STATUS | 1027 | 1028 | 1075 | 1077 |

The issue thresholds differ by 15 master ticks. At the
individual two-tick CPU lattices, the first-new SP load
issues 14 or 16 ticks earlier than the first-new MI load.
Its dependent return is six ticks later in every group.
The MI response is 26 ticks in LW issue phase 2 modulo
three and 28 in phases 0 and 1. The SP response is 50
ticks in phase 1 and 48 in phases 0 and 2. Active and inert
reads have the same response times within each address and
issue phase.

The intersected normalized Cause window is 1066–1067.
Using an inclusive sample convention identifies 1067 as the
implied Cause edge and places the maximum lead for a new read at
24 ticks for MI and 39 for SP, with the first old lead at
25 and 40. Masking MI.SP preserves both readback thresholds
while Cause.IP2 stays low. Both readback issue-to-return
apertures still cover the Cause window. The separate
SP_STATUS response leaves the internal MTC0 publication
time and the additional CPU Cause synchronization delay
unresolved.

All eight final selector ROMs passed 672 of 672 visits on
independent direct SummerCart64 NTSC Expansion Pak boots.
Their issue times, response widths, raw read values and
Cause intersections match the calibration packets. The
final selectors are 0x21–0x28 so the landed SRI1 selectors
0x0b and 0x0c keep their existing behavior. Both SRI1
orders and the scoped SMF1, SMP1, SOP2 and compact SOP1
holdouts passed on the same rebased build.

The request SHA-256 is
`43f8ef6883f3d609754e7330eabc6d5de2ad85aa9b4de21ace5899058cb5b316`.
The ROMs, EEPROM seed and packets are in
`Accu64Validation/runs/sp-signal-mi-common-source-43f8ef6883f3-scoped`.

## SPD1 in-page SP visibility across refresh

Both ROM-direct NTSC SummerCart64 Expansion Pak boots passed
all 1,248 visits in opposite orders. The 144-visit compact scope
passed cold. The unselected Default row passed in 140.766 ms
from USB dispatch through the test-end marker. The warm #2489,
#2494, #2541, #1108, #2536, #2541, #2494, #2489 sequence
passed. The two warm #2541 rows took 126.908 and 132.135 ms.
[Fixture and decoder](../rsp.md#spd1-in-page-sp-visibility-across-refresh)

The table gives the last old or busy slot and the first new or
clear slot, pooled across the two scored orders. Each visit
observes one public value. The prefix-only read agrees with the
wide byte-120 tap during the far and stable crossing settings.

| Release setting and BANK | Prefix byte 120 | Wide byte 120 | Wide byte 128 | Wide byte 248 and BUSY | Wide 128 minus 120 (slots) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Far before or after, both | 29→30 | 29→30 | 33→35 | 48→49 | +3…+6 |
| −20, −18 or −16, BANK 0 | 29→30 | 29→30 | 89→91 | 104→106 | +59…+62 |
| −20, −18 or −16, BANK 1 | 29→30 | 29→30 | 87→89 | 102→104 | +57…+60 |

For the stable crossing settings, the conservative excess over
either far control is 51–59 slots. At −8 both words are delayed
and their gap returns to 2–9 slots. At −14 and −12 the two BANK
directions and reciprocal runs capture different intermediate
outcomes. The compact row uses the independent −18 and −8 cuts
to exercise separated patterns. Every row scores payload and
terminal state. The bisection results stay observational.

The before/after BANK witnesses put each CPU release in a
24–35 Count interval relative to the projected edge. The decoder
compares taps only when their reconstructed release apertures
intersect. Intersecting apertures can still admit different
phase realizations near a transition. In the stable crossing
the second word stays at the same slot as the programmed release
steps from −20 to −16. This follows the visible first tail over
those settings. The projected intervals overlap across settings,
and local visibility can lag RDRAM service. The exact refresh
start relative to the last granted packet remains unresolved.
The earlier BRV1 capture uses a 320-byte read and different taps.

Rebuilds of ares `4836dfba` and Mupen `2b7e19aa`
with paraLLEl-RSP `d810b4fc` and Angrylion `012d1c76`
each replayed the same final parameter-1 ROM with refresh drain
off and on. Every replay completed all 1,248 visits and reported
18 timing mismatches with clean functional checks. At the
−20 and −16 settings, both engines move the second-word
transition to slots 91–94 with drain on, giving a plateau
across the stable crossing. At −18 their wide final word and
BUSY are also at 91–93, ahead of both hardware brackets.
On the far controls all four replays publish byte 120 by slot
24 and clear BUSY by slot 42. The hardware still has the old
word and BUSY set at those cuts. The rebuilt ares executable
hash differs from the historical build. Mupen component hashes
match the historical manifest.

The final scope SHA-256 values are
`3380fdbfc04f07f8c152acfd7f1a4149a90b9624487a5d9863ebd9ff2a1ce647`
and `713daf737d009c08ebb0b92bba3807f466016e865c681aff27d9eead055febfe`
with libdragon `e356bf3f56f7` and an empty exclusion list.
The first hash identifies the archive in `Accu64Validation/runs/`.
The archive retains the request, raw captures, source pins and
same-executable toggle comparisons.
The addressed request SHA-256 is
`d3ffd9f60abc5c90a5050700ee28b42718ffda71c46e34c25697a001d8744d20`.

### Phase-matched word delivery cuts

Two 864-visit scouts bracketed the edges in reciprocal orders,
far before and far after the refresh crossing. The DPC-referenced
opening covered all six CPU/RCP phases for both BANK directions.
Every phase gave the same adjacent old and new slots.

| Length | Byte 0 | Byte 64 | Byte 120 | Byte 128 | Byte 192 | Byte 248 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 128 bytes | 15→16 | 23→24 | 29→30 | | | |
| 256 bytes | 15→16 | 23→24 | 29→30 | 34→35 | 42→43 | 48→49 |

The 184-visit compact profile and both 1,164-visit extended
profiles passed on the original console. The compact profile
scores the byte-120, byte-128 and byte-248 cuts and the independent
head and tail observations at slot 42. Both extended profiles
also score the first and middle beats. Unselected compact Default
passed in 195.527 ms from USB dispatch to test end. Both warm
compact runs passed in 170.288–170.720 ms, with the BANK, SOP1
and earlier SP DMA holdouts passing in the same boot.
The far controls record
the DPC origin and their verified release phase. The crossing
visits retain the previous fixed checks and record uncertain
edges for diagnosis. These are local DMEM visibility slots.

Replaying the ROM scorer on altered hardware packets rejected
20 visits with the m1079 word timing, 24 with m1087, and eight
with a1082 in each profile. Terminal fields remained valid.
All profiles reject a common release slot for bytes 128 and 248.
The extended profiles also reject holding the earlier beats
until their packet tail is visible. The request SHA-256 is
`09f538a38990fe80acc507cbd96755cb9e9ca055ae1574c3491905bafbaf4cfe`.

## SWS1 CPU word service at the 4 MiB crossing

The two ROM-direct NTSC SummerCart64 Expansion Pak scopes for
#1036 passed 50 visits each in reciprocal orders. The unselected
original #1036 row passed in 899.786 ms from USB dispatch through
the test-end marker. The warm sequence passed both scopes, #1035,
and the original #1036 before and after them. The scopes took
1,812.300 and 1,817.952 ms when dispatched warm.
The short load sequence is inside a
multi-field sweep. Each scored combination resets the transfer
and matches release to halfline 192. Parameter zero runs the
original matrix. [Fixture and decoder](../rsp.md#sws1-cpu-word-service-at-the-first-1036-checkpoint)

The table pools both orders over settings 4,088, 4,092, 4,096,
4,100 and 4,104 Count. Actual openings were within four Count
of those settings. The first load includes a dependent copy
before its closing Count sample. All requested loads completed.

| CPU physical buffer | Cached first / total (Count) | One uncached total (Count) | Four uncached total (Count) | Uncached lead deficit before the timed loads (payload bytes) |
| --- | ---: | ---: | ---: | ---: |
| `0x335840` | 2 / 5–6 | 31–39 | 119–133 | 17,832–17,960 |
| `0x535840` | 2 / 5–6 | 26–40 | 94–110 | 8,208–8,464 |

The physical first uncached return covers 23–40 Count across the
one- and four-load arms. The fixed-age cursor after the load
window gives comparable lead-in deficits. The decoder retains
the actual apertures and signed cursor differences, including
the uncached-versus-cached timed aliases under a common
uncached lead-in. Cursor comparisons use payload offsets with
the skip holes removed. A cursor shows published progress, and
each CPU interval includes scheduling and response latency.

The pinned ares `62f67bd8` and Mupen `df8a78dd` bundles
completed all 50 visits with clean functional checks on the same
scored ROM. Ares reported timing failures in 20 visits and
Mupen in seven. Against both console orders, the cached lead-in
pre-probe cursors agree within 128 payload bytes in both engines.
With the uncached lead-in and matched pre-probe intervals, ares
leads by 11,672–11,800 bytes at the lower CPU buffer and
5,128–5,256 at the upper. Mupen leads by 2,184–2,312 bytes at
the lower buffer and trails by 512–640 at the upper.

At the upper buffer, ares completes 124–126 lead-in words
against 106–107 on the console while advancing SP farther.
At the lower buffer it completes 112–113 against 128 while
also advancing SP farther. The original upper-buffer
discrepancy is already observable before the timed loads.
The cached lead-in isolates the discrepancy to the presence of
uncached CPU demand in this fixture. The public cursor and CPU
return samples leave the internal arbitration order unresolved.

The two scope hashes are
`848c094d41a61ac66270b2d045dec70b8e8005ff38db6967cb556ebcc22cc1de`
and `cb8d232fc31b9369d48b67d453cc153fb49c35fda2145c8a86db118e16e6bf31`.
The build uses libdragon `e356bf3f56f7` and an empty exclusion
list. The first hash identifies the archive in
`Accu64Validation/runs/`. It retains the raw captures, original
engine identities and the request at SHA-256
`23d2216decd3fd1199ba4f549576bd5567a25fef1e22df6319527da2e33df576`.

## SWT1 waiting CPU stores during wide SP reads

[#2674](../rsp.md#waiting-cpu-stores-during-wide-sp-reads) passed the
360-visit sweep on a ROM-direct NTSC SummerCart64 console with an
Expansion Pak. A separate boot passed the same sweep after compact
SWT1 and #1037, then passed compact SWT1 again. The cold-menu and
warm compact visits took 142.344 and 144.518 ms from USB dispatch to
the test-end marker. The compact path uses two beam anchors per field
and checks each phase and store path separately.

The physical first SW bracket was one Count for the resident and
posted arms. Parked cached allocations took 23–24 Count. With SP
running, +4,120 produced a 32-Count dirty allocation in both full
sweeps, while +4,072 produced 36–38 Count. The tested bounds are
27–35 and 34–45 Count for those two cases. A scout at +4,080 hit both
30 and 35 Count even with the same opening cursor. Its SP observer
bracket was four Count shorter in the slower case and its store
offer was one Count later. At +4,112, separate-device paired
allocations reached 32 and 40–41 Count with the same sampled cursor.
The directed issue checks use the offsets with better separation.

| Running store path | Same-device ordered return | Separate-device ordered return | Same-device complete interval | Separate-device complete interval |
| --- | ---: | ---: | ---: | ---: |
| Resident sham | 27–45 | 29–44 | 95–112 | 93–109 |
| Clean allocation | 33–40 | 30–36 | 134–149 | 128–141 |
| Dirty allocation | 32–38 | 23–40 | 131–143 | 122–146 |
| Posted SW | 28–42 | 23–40 | 97–110 | 83–102 |
| Dirty allocation and posted SW | 45–47 | 37–54 | 143–156 | 134–159 |

All intervals are in Count. Ordered return is measured from the
stamp after SYNC to the first dependent-use stamp. Complete interval
starts before the first SW and ends after the second dependent use.
The signed paired check starts at the fence, after allocation, and
uses +4,072 and +4,080. At +4,120, a separate-device dirty-only
ordered read could take 23 or 37 Count with unchanged issue timing.
The longer read coincided with an additional 128 bytes between the
opening and closing SP cursor samples. The relative timing there
remains observational. Every visit still checks absolute timing,
the CPU backing words and guards, and the SP cursor and payload.

On the same scoped ROM, both the retained ares `2b599791` build
and a rebuild of the handoff's `af921bfe` retry-switch source
passed the exact checks and failed timing. The legacy switch
reproduced the `2b599791` SWT1 packet byte for byte. With the
correction enabled, an active posted SW still issued in one Count,
but the ordered return took 193–276 Count and the complete interval
took 262–335. A paired store reached 251 Count for ordered return,
versus 54 on the console. This comparison exposes delayed service
after the posted SW. The public cursor cannot identify which
individual SP grant delayed the CPU word.

The qualified scope SHA-256 is
`7cc7366b41188c3673d5520203978d16344b5d618be76639e2404745269efa7f`.
The archive under that hash in `Accu64Validation/runs/` contains
the ROMs, TAS-Mini captures and timing scouts, the ares build
identities, and the addressed request at
`5096a9cc33a95d60456a1dcb793074631b27106725d6d4ccfbe28027e440b64f`.

## BBS2 scanout and bank spacing

Two independent NTSC direct SummerCart64 boots of #2840 parameters 5
and 6 pass all 144 visits each. Compact Default #2868 also passes both
12-visit dispatches in 177.7 and 177.3 ms between the test markers.
BBS1 #2840 parameters 0 and 1, and #854, #855, and #1037 pass on the
same warm boot.

The quiet DPC origin and Count triplet check phases 0 and 3 at the
fixed `0x801ea27c` load. The physical VI edge is 520→522 for blanking
and 140→142 for the active line. Each packet retains both Count
brackets, SP cursors and RI words. Both RI BANK states are represented.

| Scanout | Same-bank gap 0 loads | Same-bank gap 0 bytes/load | Same-bank gap 1–2 bytes/load |
| --- | ---: | ---: | ---: |
| Vertical blank | 390–391 | 125.6–127.3 | 249.3–251.7 |
| Visible | 356–357 | 107.8–108.9 | 189.8–191.4 |
| Active line, fetch closed | 387 | 125.9–127.3 | 250.2–252.1 |

The same-bank one-clock transition survives visible scanout. Compared
within visit and phase, visible scanout removes 10,336–11,160 SP
bytes at gap 0 and 15,000–15,896 at gaps 1 and 2. The other bank
loses 16,928–19,616 bytes across the three cadences. Closing
horizontal fetch on that active line brings all six byte contrasts to
within 1,536 bytes of blanking.

The `Accu64Validation/runs/bbs1-visible-release-df3acf5522f6/`
archive retains exact ROMs, reciprocal packets and decoded signed
contrasts. Addressed request SHA-256
`df3acf5522f692ae49ed7fdbc753dc5d7f3471962ce54cb0c612de1d44144d57`.

## BBR1 parked CPU read prefixes

Two independent NTSC direct SummerCart64 boots of #2840 parameters 7
and 8 pass all 768 visits each, including 192 matched quartets per boot.
Compact Default #2869 passes its eight visits at 186.837 and
177.863 ms between test markers. The first and reordered guest
callbacks both take about 175.25 ms before cleanup. BBS1 #2840/4,
BBS2 #2840/5 and #2868, and #854 and #855 pass the predecessor checks.

Both CPU placements take exactly 50 CPU clocks through the first
original tap with H_START closed, then 45 per extra load. On the
visible line the original first tap is still 50 clocks. The second
tap moves from 95 clocks closed to 122–135 on the same bank and
114–129 on the other. The signed same-minus-other contrast is
+4…+12 at two loads and +38…+74 at 24 loads. Closed scanout gives
zero bank contrast at both cuts.

Delaying the pre-loop wait by 32 Count moves the delay into the
first load at the qualified openings. Its tap takes 65–71 CPU
clocks across the two banks. At +48 Count the first three loads
match the closed timings exactly. This ties the delay to the
opening near the beam edge. The CPU brackets leave the exact
VI request and CPU grant ordering unresolved. Intermediate
boundaries, including the variable 36-load cut, remain in raw data.

The archive `Accu64Validation/runs/vi-bank-release-clock-731ef90663fd/`
keeps the exact ROMs, phase-matched comparisons and warm holdouts.
Addressed request SHA-256
`731ef90663fd5f3aed2d440ae649a3f80b3f03fccb06a8d11a7178ca0420ed67`.

## BBR1 precise read train

The [compare-edge profiles](../rsp.md#compare-edge-parked-read-train)
passed 544 visits each with an NTSC Expansion Pak and direct
SummerCart64 boot. The halfline-142 compare was bracketed in 5 Count
and every opening retained its requested DPC phase, 0 or 3. The
timed uncached LW stayed at `0x801ea27c`. The packet retains the
RI BANK samples on both sides of each train and the paired H-closed
controls. Compact #2869, the older #2840:7 profile, and the
#2840:0xB cadence scope all passed.

| Scheduled opening age (Count) | Qualified timing on original hardware |
| ---: | --- |
| 365 | First read takes 50 CPU clocks in both rings |
| 379 | First read takes 50. Through two reads, visible excess is +19…+25 clocks in the other ring and +27…+30 in the same ring |
| 397 | The visible first read takes 81–90 clocks against 50 with H closed |

At +391 the first forward scout contained valid 50- and 93–96-clock
first reads, which failed its provisional exact first-read grade.
The reciprocal scouts showed both outcomes. The +397 cut delays the
opening enough to exercise the first-read stall. The +391 visits keep
the mixed timing as observations.

At +379 the 0-to-3-NOP increase in the 11-load same-bank minus
other-bank excess is +51…+60 clocks in the scored captures. The
3-NOP other-bank excess is +36…+40 there. At +391 the equivalent
other-bank excess is +75…+81 and the bank contrast can fall to zero
or reverse. Prefixes 10 and 12 retain the neighboring measurements.

At +365 in the scored forward order and phase 0, both pinned
emulators match the two-load other-bank result. At 27 loads, ares is
57 clocks later than the console and Mupen matches. At 28 and 29
loads both are 37 clocks earlier. These comparisons share a beam
aperture, refresh configuration and the visible RI BANK endpoints.
The empty controls have exact timing. The changing residual leaves
the affected later boundaries observable without assigning
individual VI grants. Both trials passed both precision profiles.
Their rebuilt forward control packets also matched the supplied
older BBR1 packets byte for byte.

| Order | Scoped ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `94520f5335863e6e6b9cb3b08330af1f9f668a960f34ca6aec8b46b4820b2ebb` | `9f85ee0fc4a591057ba1dd55119cca588bca224624ae0752ab191d442f870740` |
| Reverse | `2e79dcb14f612b7016259aa4da073585841e0bc8b36014e8bdd27585655dd52a` | `5fee6b37eb3d3b03012bee0ee5257a862f66da4ed73656c3203699d23e0944d5` |

The addressed request SHA-256 is
`dfce0064020a9aad782fc6d70e2de36c458409f49e8cee0e042cc60a8f3d3cb0`.
The full measurements and replay manifests are under
`Accu64Validation/runs/bbr1-precise-read-train-dfce0064020a-scoped/`.

## BBR1 first-high Cause read train

Both #2840 selectors `0x15` and `0x16` passed 352 visits each
on independent NTSC Expansion Pak SummerCart64 direct boots.
The prior `0x13` holdout passed 544 visits and the `0x0d`
preload sweep passed 160. Compact #2869 passed.

The observer used the line-140 IP2 witness, surrounding CURRENT
reads and 21 consecutive Cause samples to date the line-142
transition in CPU clocks. All final visits retained a single
low-to-high transition, the requested DPC phase and the RI
and parked-SP snapshots. The Count pair preceding the train
identifies its CPU half. The guest reconstructs the two adjacent
Cause sample positions and verifies that they agree with the
timestamps used to schedule the worker. The fixed first LW
remains at `0x801ea27c`, seven CPU clocks from the final
opening stamp. The six original compact prefix arms retain
their CURRENT reference. The two compact preload arms use
the first-high reference, and the `0x13` holdout uses its
original Cause bracket.

Each H-closed visit has a 50-clock first read in phases 0 and
3 or a 49-clock first read in the other phases, and another
45 clocks for each extra read. The scout exposed the one-clock
quiet offset at the added phases. Both final orders passed the
phase-specific exact bands and the early +379 and late +397
visible first-read checks. At +394, the other-bank first read
took 50 clocks at a first-LW age of 796 and 95–96 clocks at an
age of 799. Both outcomes occurred at both sampled DPC phases
with BANK 1 at both RI endpoints.

| Other-bank prefix | First LW after first high, CPU clocks | Measured duration, CPU clocks |
| ---: | ---: | ---: |
| 28 at +365 | 737–741 | 1,382–1,385 |
| 28 at +368 | 742–745 | 1,382 |
| 28 at +368 | 747 | 1,419 |
| 28 at +371 | 748–753 | 1,413–1,418 |

The two-read controls at +365 equal the phase-specific quiet
times. The 28-read timing change is visible over a few CPU
clocks of launch displacement and appears after the first two
reads. The table pools both final hardware orders.

The default-timing ares `46423a92` and Mupen `7556378d` builds
passed both exact scoped ROMs. At 751 clocks after first high,
the final forward phase-3 other-bank 28-read arm took 1,415 on
the console and 1,413 in ares with matching RI snapshots. In
the pre-repair capture at 747 clocks and phase 0, the reverse
other-bank 28-read arm took 1,419 on the console and 1,418 in
Mupen with matching RI snapshots.
The reverse ares arm also took 1,418 there, with BANK 0
instead of BANK 1. The pre-repair captures also contain a
cross-order comparison at 798 clocks and phase 3. The console's
other-bank first read took 50 and Mupen took 96 with matching
RI snapshots. The raw comparisons retain the order, phase and
both BANK endpoints.

The pre-repair compact candidate reproduced a 50-clock read at
zero offset against the existing 42-clock check. A matched
`main` control took 42. The failing read had the expected
programmed origin, phase 0, BANK 1 and an opening within the
old CURRENT bracket. Settling the origins alone still produced
50 clocks. The dense calibration found 42 clocks at every
valid zero-offset opening from the +290 through +1400 gates,
in both BANK states. The compact repair settles each origin and
gates the opening from first high at +368. On the repaired
original-console capture, the −32 and zero arms both issue at
742 CPU clocks after first high with matching phase and RI
snapshots. They take 50 and 42 clocks respectively.

The addressed request SHA-256 is
`2f5bd1daee925a52e6a51f17b9a0952718e916d27b74aa1ad545eae31013acc3`.
The unselected ROM SHA-256 is
`1e40b2a8f3e441c9055e8f2daa757940bb1d08896ab99d6010b1ac453379e293`.
Raw Cause trains, matching apertures and native manifests are
under `Accu64Validation/runs/bbr1-first-high-read-train-2f5bd1daee92-scoped/`.
[Fixture and decoder](../rsp.md#first-high-ip2-in-the-parked-read-train)

## BBR1 vertical preload with H closed

Two independent NTSC direct SummerCart64 boots passed all 160 visits
and 40 matched quartets each. #2840/0xD started in forward order and
#2840/0xE started in reverse order.

The 320-wide RGBA16 sweep places the calculated preceding source line
at `0x630000` plus the programmed origin offset. Across the −64 and −32
offsets, the preceding-page load at `0x62ff00` takes 42 CPU clocks and
the center-page load at `0x6307f0` takes 50. At zero, +32 and +64 they
take 50 and 42 respectively. Both loads take 50 with empty V. The
signed active-minus-empty saving tracks the preceding source line at
halflines 142 and 144 after compensating by one pitch. The aligned
offsets resolve the crossover between −32 and zero bytes.

The compact #2869 row retains six original checks and adds two
center-page first-load cuts, at −32 and zero. Its first and reordered
warm dispatches complete in 8,216,108 and 8,216,106 Count in ROM
(195.912 and 177.887 ms between USB markers). Both record the 50-to-42
transition. BBR1 #2840/7–10, BBS2 #2840/5 and compact #2868 pass the
warm controls. The full original first-load quartets remain available
in #2840/7 and #2840/8.

The archive `Accu64Validation/runs/vi-vertical-preload-page-01bfa777f199/`
retains the scoped ROMs, guarded DPC and VI edge brackets, both Count
halves, raw RI snapshots, and a scout with the CPU probe in the following
page. Addressed request SHA-256
`01bfa777f199d6c34ea2092740dde3aa90301d486e81d78316308d208344c451`.

## RSC1 CPU-issued IPL3 clear offers and drain

The [#2536 RSC1 selectors](../rsp.md#cpu-issued-imem-clear-offers-and-drain)
passed all 56 visits on each of two independent ROM-direct NTSC
Expansion Pak boots. The compact selector passed eight visits. The
guest retained rising BANK brackets and DPC-relative residues zero
and five with VI stopped, and checked the entire destination and both
guards of each contiguous range.

| Tight-poll hardware interval | First clear group | Second clear group |
|---|---:|---:|
| First to final offer, Count | 350,677–350,687 | 463,071–463,077 |
| Final offer to BUSY fall, Count | 102,245–102,283 | 7,664–7,699 |

The matched spaced poll shortened the sum of both first-to-final offer
intervals by 570–599 Count. The ares and Mupen replays of the exact
forward cartridge passed all functional guards. Each engine missed the
long timed groups. At matching placement and measured phase, the
tight-poll offer sum was 108,165–108,183 Count early on ares and
103,801–103,817 Count late on Mupen. The benchmark issues each clear
group from idle at its own BANK reference. The original loader's
combined interval includes cross-group history and cartridge execution.

## RSW1 outgoing SP write service

The [#2536 RSW1 selectors](../rsp.md#outgoing-sp-write-service) crossed
four physical placements, seven row geometries, and six realized
DPC-relative launch phases on direct SummerCart64 NTSC Expansion Pak
boots. Both scored orders passed all 552 visits. The first offer opened
219–226 Count after the upper BANK sample. The long trains use a common
IMEM pattern, three contiguous offers from idle, and a primer at the first destination minus eight
bytes. Each placement gets a fresh DPC reference, and each visit uses
its own rising RI BANK bracket with refresh enabled. A register-only
park makes the quiet control start polling near expected retirement.

The table gives the signed `0x408` minus `0x008` first-retirement
envelopes for matched tight queues. All intervals are Count ticks.

| Bytes per descriptor and row width | Offset contrast |
| --- | ---: |
| 1 MiB, 4,096 bytes | 1,321–1,410 |
| 256 KiB, 4,096 bytes | 309–378 |
| 256 KiB, 2,048 bytes | 671–752 |
| 256 KiB, 1,024 bytes | −55 to +38 |

The 1 MiB gap follows the offset at both physical bases and persists
with quiet single transfers. The shorter transfers separate the effect
of width from the amount transferred. The 2 KiB row contrast at
256 KiB exceeds the 4 KiB row contrast. The 1 KiB row contrast is
within the poll brackets. The short controls place the 1 KiB write
within or across a 2 KiB boundary at the same transfer size. Its
observed interval is 101–150 Count at either offset and with one or
two rows. The 512-byte controls span 66–114 Count. These visits grade
the short transfer lengths and leave individual short page and row
costs observational.

The Mupen `c06a3eb1` build matched each payload, guard witness,
primer, and settled cursor in both orders. Each order had 504 visits
with timing mismatches. The long transfers gave nearly equal service
at the two offsets.

The existing RSC1 compact selector and the original #2536 Default both
passed. The unselected ROM's compact Default USB dispatch took
113.473 ms.

The first, middle and final service intervals and the measured
third-offer-to-idle drain are retained separately under
`Accu64Validation/runs/rdk-sp-write-service-a92e730f8fbf-scoped/`.

## RWB1 outgoing SP write destination boundaries

Both direct SummerCart64 NTSC Expansion Pak boots of
[#2536 RWB1](../rsp.md#outgoing-sp-write-destination-boundaries)
passed 288 visits. Every first offer began 219–226 Count after
the upper BANK sample. The first destination, width, SKIP and source
bank are crossed at six DPC-relative phases in both observer
schedules. Every phase retained both offer and retirement brackets.

The signed first-service differences below use same-phase visits
with overlapping BANK-to-offer intervals. Values are in Count
ticks and cover both orders.

| Geometry and offset subtraction | Late single poll | First tight-queue retirement |
| --- | ---: | ---: |
| 2048-byte rows, `0x080 − 0x078` | −655 to −559 | −679 to −599 |
| 2048-byte rows, `0x088 − 0x080` | +979 to +1081 | +977 to +1064 |
| 2048-byte rows, `0x400 − 0x3f8` | −622 to −527 | −644 to −576 |
| 2048-byte rows, `0x408 − 0x400` | +938 to +1033 | +1064 to +1131 |
| 1024-byte alternating offsets, `0x408 − 0x008` | −51 to +48 | −32 to +41 |
| 1024-byte fixed offset with SKIP, `0x408 − 0x008` | +781 to +887 | +1129 to +1205 |
| 4096-byte rows, `0x408 − 0x008` | +231 to +329 | +309 to +379 |

The aligned starts at `0x000` and `0x080` were within uncertainty of
each other. The unaligned `0x008`, `0x088` and `0x408` share the same
128-byte residue and have different first-service times. Holding the
2 KiB placement fixed with SKIP restored the offset contrast for 1 KiB
rows. It also made `0x088` faster than its own alternating control.
The observations constrain row recurrence as well as short packet
boundaries. They leave the exact per-row rearm mechanism open.

At both 2 KiB source controls the signed DMEM-minus-IMEM
first-service intervals included zero. The earlier RSW1 remains a
separate placement and observer check. The RWB1 cartridge, exact
request revision, raw packets and separate first, middle and final
service brackets are in
`Accu64Validation/runs/rdk-sp-write-boundary-a630e46fc962-scoped/`.

## RWB1 outgoing SP tail rearm

The direct cold reciprocal scopes each check 252 visits. The
same-phase late single-poll comparison for 2048-byte rows
adds about 630 Count at `0x088` relative to `0x008`.
The candidate 128-byte packing gives both rows 17 packets.
At `0x008` the short fragment also opens the new page. At
`0x088` a full packet opens the page before the same final
fragment. The offset contrast is still positive at 64 bytes
and includes zero at 72, 80, 88, and 96 bytes. This varies the
observed cost while keeping the modeled packet count fixed.

At the fixed 2 KiB stride, a contained 120-to-128-byte increment
adds roughly 95 Count over 128 rows. The 128-to-136 increment
adds roughly 700 Count. Subtracting the first one-beat increment
leaves an excess close to the `0x088 − 0x008` contrast, without
a page crossing inside the short rows. The contained 1024-byte
offsets at `0x000` and `0x008` agree within the brackets. Starting
the same row at `0x408` crosses the page and adds about 400 Count.
These are service and retirement intervals of complete descriptors.
The experiment leaves the internal split between activation and
local rearm unresolved.

The preserved RSC1 tight-poll control places the first and second
boot groups at 452,926–452,967 and 470,738–470,774 Count on the
console. The archived packet-service trials give 447,154–447,215
and 469,406–469,444 in ares, and 446,881–446,918 and 469,507–469,540
in Mupen. This larger residual in the first group persists under
the shared packet-service change.

The scoped ROMs, matched per-phase signed intervals, raw first and
second FULL and final BUSY brackets, and separate RSC1 comparisons
are in `Accu64Validation/runs/rdk-sp-tail-rearm-6cb35add62f8-scoped/`.
[Fixture and decoder](../rsp.md#outgoing-sp-tail-rearm)

## RWB1 contained SP row rearm by stride

Both scored original-console orders passed all 162 visits. These
are the unions of the matched first-BUSY signed Count brackets
across all six phases and both orders. The first status poll
opened 1034–1050 Count after the offer bracket. It preceded
the last observed BUSY by at least 651 Count.

| Width minus 128 bytes | 256-byte stride | 1024-byte stride | 2048-byte stride | Interaction, 2048 minus 256 |
| ---: | ---: | ---: | ---: | ---: |
| 120 | −143…−48 | −112…−13 | −142…−47 | −94…96 |
| 136 | 1028…1129 | 898…1000 | 649…746 | −480…−282 |
| 152 | 1028…1129 | 898…1000 | 649…746 | −480…−282 |
| 168 | 1028…1129 | 898…1000 | 649…746 | −479…−282 |
| 192 | 1079…1176 | 1031…1132 | 952…1046 | −224…−33 |
| 200 | 1094…1191 | 1073…1174 | 1043…1139 | −148…45 |

At 136 bytes the extreme-stride interaction is about −380
Count over 112 additional page turns, or −4.5 RCP clocks per
additional turn. The full bracket converts to −5.71…−3.36 RCP
clocks per additional turn. All comparisons pair the same
realized DPC phase and carry the BANK-opening and retirement
brackets.

The 136-, 152- and 168-byte widths share a plateau at each stride.
The interaction shrinks for the 192- and 200-byte widths and
includes zero at 200 bytes. The 120-minus-128 control also includes
zero in the interaction between the two extreme strides. The
tight 128/136 pairs reproduce the negative interaction at the
first FULL fall, −424…−272 Count, and across the three-descriptor
queue, −1179…−980 Count.

The pinned ares a409 and Mupen m409 runs each flag 90 timing
visits per order with matching payload and terminal address
witnesses. The 136-byte late interaction spans −80…113 Count
in ares and −146…86 in Mupen across the two orders. The equivalent
tight-queue first retirement also spans zero in both engines.

The earlier RWB1 and RSW1 scopes and cold #2536 Default row
passed. The compact Default check passed in 115.803 ms. The
ROMs, exact raw brackets and per-phase contrasts are in
`Accu64Validation/runs/rdk-sp-rearm-stride-6b1d21519350-scoped/`.

[Fixture and decoder](../rsp.md#contained-sp-row-rearm-by-stride)

## RPF1 bounded SP register polls

The two direct NTSC orders of #2536 each contain 336 visits. They
use the cached RSW1 image at `0x801a6000`. A fresh rising BANK
bracket and the realized DPC-relative Count opening accompany
every visit. Each signed comparison uses the same one of the six
DPC phases and overlapping BANK-to-opening intervals.

The first and second WR_LEN brackets were one Count each, with
six Count between them and four more to the first read opening.
The first FULL or BUSY bracket was 11–12 Count while idle,
13–14 with one descriptor and 29–30 with two. In the equal-length
NOP control the bracket was one Count at every descriptor depth.
The native Ares and Mupen replays reproduced the offer and opening
gaps and took 47–48 Count in the first two-descriptor FULL
bracket. This puts the additional delay inside the first load
bracket, after the measured opening.

At 256 polls the natural and fixed-trip two-descriptor FULL loops
reached the same later cadence. The measured ranges below are
from the first poll opening to the last, in Count.

| Offset | Fixed trip, one descriptor | Natural FULL, two descriptors |
| ---: | ---: | ---: |
| 0 | 5131–5132 | 5149–5150 |
| 8 | 5182–5183 | 5200–5201 |
| 136 | 5141–5142 | 5161–5162 |
| 1032 | 5092–5093 | 5111–5112 |

The fixed-trip idle FULL control took 4973–4975 Count. The
same-layout NOP control took 2295–2296. FULL and BUSY at offsets
0 and 1032 produced the same endpoint ranges to within one Count.
The ROM scores individual opening and closing intervals and
the signed placement and depth contrasts. The longest windows
allow roughly one poll of variation, with the uncertainty from
each endpoint carried into its signed contrast.

The compact #2536 Default dispatch passed in 116.261 ms. The
full-length RWB1 tail-rearm selectors `0x17` and `0x18` passed
252 visits per order on the same release build.

Packets, exact ROMs, endpoint reports and holdouts are in
`Accu64Validation/runs/rdk-sp-full-cadence-11059b8bca64-scoped/`.
[Fixture and decoder](../rsp.md#bounded-sp-register-polls)

## RPL1 SP setup writes and first FULL reply

The reciprocal #2536 selectors `0x1d` and `0x1e` each cover 864
visits. The 24 width and gap combinations include six setup
patterns at each of six DPC-relative phases. Each pair also has
overlapping rising-BANK-to-first-offer intervals. In every visit,
the two SP_WR_LEN position brackets were one Count each, with
six Count between them. The FULL read opened four Count plus
half the selected CPU-clock gap after the second offer closed.

At zero added clocks the FULL brackets were as follows. All
numbers are Count.

| Setup | 2048-byte rows | 16- and 32-byte rows |
| --- | ---: | ---: |
| Idle | 11–12 | 11–12 |
| First launch only | 13–14 | 13–14 |
| First launch and second SP_MEM_ADDR | 18–19 | 18–19 |
| First launch and both second address writes | 25–26 | 25–26 |
| Both launches | 29–30 | 31–32 |
| All setup except first SP_WR_LEN | 23–24 | 23–24 |

The local address was the first second-setup write whose
addition delayed the bracket. Each address write contributed
before the second WR_LEN. The two-launch bracket was longer
for contained short rows even though all three widths had the
same launch spacing. The CPU timestamps include setup and
the register reply in the same bracket and establish the
effect of each matched instruction change.

With 2048-byte rows, the first-only reply matched idle at
+8 CPU clocks, the local-address arm matched first-only at
+16, and both address writes matched the local-only arm at
+24. Both launches took 13–14 Count at +32, and all six
patterns matched the idle reply at +64. Some later active
cuts showed a smaller excess again. The 131,072-clock
control reached 11–12 Count for all widths and modes with
both DMA flags clear. Omitting the second WR_LEN preserved
the first DMA's retirement cursors and the entire second
destination.

The ROM checks each calibrated early bracket and the drained
control against adjacent Count readings that account for the
two CPU halves. The later active reply values are recorded
individually. Every visit still checks the opening schedule,
DMA state and data.

The pinned Mupen replay kept the offer and opening gaps.
At zero added clocks and 2048-byte rows it measured 20–21
Count after the second local address, 33–34 after both
addresses, and 47–48 after the second WR_LEN. At +64 clocks
the two-launch bracket still took 15–16 Count. The 16- and
32-byte two-launch brackets at zero gap were 24–25 and
25–26 Count, respectively.

The two RPF1 holdouts passed all 336 visits per order and
reproduced the earlier first-reply widths in every cell.
The compact #2536 Default dispatch passed in 116.859 ms.

Packets, exact ROMs and host reports are in
`Accu64Validation/runs/rdk-sp-launch-drain-f3ac4400912e-scoped/`.
[Fixture and decoder](../rsp.md#sp-setup-writes-and-the-first-full-reply)

## SLP1 reciprocal local-port and XBUS order

The scoped ROM at `e803fed5` passed 1,402 visits on each of two independent
direct SummerCart64 NTSC Expansion Pak cold boots. Selector 3 passed 117
compact visits. The unselected Default dispatch passed in 84.563 ms from
USB command to test end. DLG1 #1040/1 and MBC1 #2433/4 passed 644 and
2,120 visits. The #1460 holdout completed 152 visits on the candidate
and the unchanged base.
[Fixture](../rsp.md#sp-local-port-ordering-and-xbus-command-data)

### Openings and CPU bridge reply

The CPU image at `0x80216000` opens at `0x802161c0`, releases the RSP
at `0x802161e8`, offers the primary at `0x80216218`, queues the
successor at `0x80216240`, and takes the single tap at `0x8021626c`.
The RSP uses IMEM `0x700`, a candidate slot at `0xd80`, and the
separate fetch target at `0x200`. With the primary offer's end as
zero, BANK lies within −139…−38 Count, the offer within −1…0, and
the successor offer within +4…+5. The marked early-RSP control opens
the competing DMA or XBUS request after a 64-Count lead. The two
placements use DPC-relative phases 0 and 2. VI is parked at beam
zero with refresh enabled.

| CPU probe at the first cut | Observed Count | Guest band |
| --- | ---: | ---: |
| Dry | 16 | 15–18 |
| Incoming | 80 | 74–88 |
| Outgoing | 71 | 65–78 |
| Incoming with successor | 77 | 70–85 |
| Outgoing with successor | 68 | 62–76 |
| Each settled late control | 16–17 | 15–18 |

At the +24 cut, the matching DMEM, disjoint DMEM and opposite IMEM
reads take 58 Count with incoming DMA and 48–49 with outgoing DMA.
Independent SP_STATUS reads take 13–15 Count. Queuing a successor
gives 59 and 50 Count for the data reads and 13 for SP_STATUS. This
is evidence of a bridge stall shared by several addresses. The
reciprocal single-word visits identify value ordering in the local
word itself. At the +40 cut, the CPU store brackets are +43…+45
Count and the RSP gets the CPU tag in placement 0 and the resident
tag in placement 1 on both boots. Phase and placement vary together
at this cut. The guest grades the explicitly separated producer-first
and reader-first controls.

### Independent data witnesses

The solo RSP read controls bound first incoming visibility to
+22…+64 Count across both placements adjacent to the first 128-byte
seam. The outgoing RSP store controls bound the last source read
of the sampled word to +16…+45. These are conservative bounds
from instruction issue and BREAK around independent tagged visits.
The CPU bridge can still return at a later time than those local
observations.

With a successor queued, the initial CPU load returns the primary
tag at +9…+86. The distinct STATUS visitor reports BUSY and FULL
at +27…+40. The queued successor becomes visible between the RSP
bounds of +82 and +143. The final outgoing destination instead
places the successor's sampling at +64…+104. Thus the two queued
descriptors can produce different tags. The retained intervals
leave individual parcel grants and arbitration inside their
overlap unresolved.

The pre-offer RSP store selects its new SetFillColor tag through
XBUS and the mapped copy retains red. The delayed RSP store leaves
the original red visible through either route. At the +12 cut
the XBUS cursor has reached its 40-byte END during
+16…+29 Count while the mapped cursor still shows START.
Color observes the accepted command word and DPC_CURRENT observes
fetch progress. The separate FullSync asserts MI.DP after those
observations. In the instruction arm, the early call returns the
resident tag and the late same-bank call returns the copied tag.
The opposite-bank copy leaves the resident opcode even though
the DMA reaches DMEM and the common BREAK witness fires.

### #1460 holdout phase correction

The original host decoder predicted the split active visit from
72 NOPs alone. The candidate and the unchanged `395e2d12` base
both returned resident operands `10 40` on visit 3 at that cut,
while the other three visits returned copied operands `20 80`.
The failing visit's call aperture spanned DMA payload offsets
1,904…2,544, versus 2,416…3,056 for the closest passing control.
The earlier cursor diverges before the producer call and the
failing aperture overlaps the tagged qwords at IMEM `0x7f8` and
`0x800`. The lag coincides with a later beam-relative opening.
The revised decoder checks against that DMA aperture, retains
both complete pairs when the aperture crosses the tagged qwords,
and checks the unambiguous early and late visits. Both original
packets pass the repaired decoder. The original console verdict
and settled DMA, BREAK, ACK and final IMEM checks pass on both
ROMs.
[RSP COP0 and DMA register descriptions](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

### Pinned emulator replays

Both pinned emulators finished both 1,402-visit scopes and raised
only the early bridge timing flag. The ares dry load took 12 Count
and its queued outgoing load took 101. Mupen took 67–68 Count for
isolated incoming and 98–99 for queued incoming and outgoing.
Mupen also returned the successor tag at the earliest queued
incoming load where hardware returned the primary. The exact
replay packets retain the different data and timing outcomes.

## SLR1 crossed local port and XBUS

Both reciprocal direct-console scopes pass all 494 visits.
The compact scope passes 228 visits and retains both physical
phases, both addresses, and the queued-incoming comparison at
the two BANK ages.

The CPU image opens at `0x802161c0`, releases the RSP at
`0x802161e8`, offers the request at `0x80216218`, and samples
at `0x8021626c`. The scalar RSP operation stays at IMEM
`0xd80`. Both reciprocal schedules and compact Default retain
the guarded DPC origin, the attained Count triplet, a fresh
rising RI BANK bracket, and quiet VI. Each address runs at
physical phases 0 and 2. The same CPU and RSP word tags follow
the agents throughout the cross.

The dry +40 Count CPU-store cut reaches a +43…45 Count write
bracket in both phases. The table records what the RSP reads
on either DMEM address.

| DPC phase | Last resident read | First CPU-tag read |
| --- | ---: | ---: |
| 0 | 55 NOPs | 56 NOPs |
| 2 | 56 NOPs | 57 NOPs |

The flip follows phase at both `0x47c` and `0x484`. With the
actors reversed, the dry CPU read sees the RSP tag through 55
NOPs and the resident word from 56 onward, with the same
+43…59 Count CPU reply in the scout. Known early writer and
early reader controls reproduce both tag values in each cell.
The RSP reports its word before the independent BREAK marker.
These observations identify the selected word and leave the
exact local-port service instant unresolved.

At the separate +24 cut, the 426-visit scout measures 58…60
Count for incoming data replies and 49 Count for isolated
outgoing data replies, on the same word, disjoint DMEM and
same-offset IMEM. Queued incoming gives 59 Count in that scout
and 61 in the first scored boot, with matched opening, tags
and cursor samples. Queued outgoing gives 48…50. SP_STATUS
returns in 13…15 Count. BUSY is set for both directions and
FULL is set in the queued arms. The paired diagnostic moves
the opening 512 Count beyond the BANK bracket. Both openings
still admit 59 and 61 Count queued-incoming replies, so the
ROM grades 59…61 for that class. CPU and RSP
cursor samples record different parcel advances in some
outgoing visits. The late CPU data reply spans all three
address routes, and the tag and cursor evidence stay separate.
The ROM scores the bridge bands and retains per-visit reply
and cursor samples. RI is read outside completion loops.

Warm ALL reached a phase-2 isolated outgoing reply of 47 Count
at the fresh BANK cut. The unmodified main ROM reproduced 47 Count
at the delayed BANK cut, on disjoint reads with both word placements.
The CPU tap opened at +28 Count in both cases, with the same relative
release and offer brackets. The loaded word, donor marker and DMA
completion checks passed. Phase-2 isolated outgoing replies now score
47–50 Count at both cuts. The phase-0 and queued-outgoing bands each
retain 48–50 Count.

The new XBUS lists start at `0x460` and `0x468`, so the
SetFillColor payload is the corresponding scalar target.
A matched RSP store selects blue with four NOPs and the
resident red with eight. The phase-2 refinement sees red
from five NOPs at both addresses. The forced writer-first case also
selects blue and the reader-first case selects red. The
mapped RDRAM twin selects red in each order, while the
resident writer's DMEM tag still settles to blue. The
independent +12 CPU cursor read sees XBUS at its first END
(`0x488` or `0x490`) within +16…29 Count. Mapped reads in
that interval see START or START+8. Separate mapped taps
check the cursor before the first END and after it settles.
The middle mapped tap records progress within the list.
The later FullSync, DP IRQ and final
framebuffer guard are verified separately. The command
color establishes which payload was consumed.

The same-bank IMEM copy retains the resident `0x1421`
operand for the early call and exposes `0x2572` on the later
call. The dry and opposite-bank visits execute the resident
opcode. The tagged program remains at the unused IMEM
`0x200` pair. Each visit verifies both words, the surrounding
guards, the RSP return marker and BREAK, so the packet
distinguishes an executed instruction from a backing copy.

The exact-ROM `a487` and `m487` replays finish all 494 visits
in each order. Ares differs on 135–136 bridge and 34–36 ordering
checks. Mupen64Plus differs on 111–112 bridge and 44 ordering
checks. The exact ROMs, console packets, native component
identities, initial guard control and BANK diagnostic are retained in
`Accu64Validation/runs/slp1-fixed-phase-xbus-local-race-7f12e5698480-scoped/`.

[RSP COP0 and DMA register descriptions](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

[Fixture and selectors](../rsp.md#fixed-phase-sp-local-word-ordering)

## SRA1 isolated SP length and data visibility

SRA1 #4123 originally passed a 216-visit compact scope and all
666 visits in each of eight reciprocal scopes on original
NTSC Expansion Pak hardware booted directly through SummerCart64.
Both #2856 SRP1 holdouts passed their 624 visits and the current
#2856 Default holdout passed all 180. All checked terminal data
and guards agree with their corresponding archived controls.

The independent DPC phase gate and RI fits retain the original
CPU and RSP launch PCs and both BANK directions. The quiet and
+16 Count scopes bracket the isolated probe offers at −522…−378
and +21…+163 master ticks from the projected BANK event,
respectively. Quiet shows terminal RD_LEN and DRAM cursor by
slot 12, while BUSY and the DMEM sentinel persist through slot
22. In the +16 Count control BUSY and the sentinel persist
through slot 26 while length and cursor are terminal. The
−12 Count scope contains both held and advancing register
values, with overlapping independent read brackets.

The in-ROM crossing check requires the held values only when
the full fitted release bracket falls within −846…−834 master
ticks relative to the RI read cutoff. Other edge observations
retain legal values and the same-visit prefix order. The scorer
replay rejects immediate advancement in 36 forward and 29
reverse length visits. It rejects a held old RD_LEN in 48 of
48 compact length targets and 180 of 198 expanded quiet length
targets per order. Early publication and premature BUSY clear
both fail the separate compact sentinels. The readback windows
leave the exact RI grant and local acceptance instants unresolved.

[Scoped ROMs, raw packets, signed pairs and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-rdlen-interior-acceptance-841dd881a3d8-scoped/README.md>)

### SRA1 Default dispatch budget

The 216-visit row took 1,849.081 ms in the [integrated preflight](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-rdlen-interior-acceptance-5cb1b0b1-budget/README.md>).
A separate original-console profiling capture spent 18.979 ms in
setup, 151.359 ms sampling and 1,802.551 ms fitting the independent
BANK and cutoff constraints. The revised profiling build spent
18.976 ms in setup, 98.545 ms sampling, and 19.597 ms in the fit.

The revised Default row completes 141 visits. Three independent
cold menu dispatches passed in 184.903, 185.012 and 181.522 ms.
It retains the 120 independent BANK observations and the original
training and holdout assignment for those observations. The quiet
slot-21 length and cursor show advancement while the independent
BUSY and DMEM reads still see the held values. At slot 24 BUSY
has cleared and DMEM holds the published word. The dry two-read
marker remains an exact control at each launch phase.

The fitter decodes the raw constraints once and intersects their
affine bounds in separate training and holdout arrays. The same
surviving clock and cutoff rates project the same trained epoch
intervals. Replay of the archived SRA1 and SRP1 witnesses preserves
the exact model counts and projected brackets, including across
Count rollover. Invalid held BANK and held cutoff inputs fail
their respective checks independently.

All eight expanded selectors passed their unchanged 666-visit
schedules. The 180-visit #2856 Default and both 624-visit SRP1
holdouts matched their archived terminal checks. Replaying the
final SRA1 and SRP1 packets also matches the previous fitter
exactly. The archived comparisons retain raw changes near
unresolved edges separately from the exact verdicts.

[Dispatch measurements, scoped ROMs and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/sp-rdlen-interior-acceptance-budget-838f3c7a4391-scoped/README.md>)
