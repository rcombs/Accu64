# RDP texture load and TMEM qualification

[Qualification overview](../qualification.md) · [Test documentation](../rdp.md)

## LoadTile width reruns

The unchanged `ffd68a8` build passed #1412–1415 at cold startup. Its
first warm `ALL` failed #1412 and skipped #1413–1415. Resetting the
command cursor before each list build restored all four LoadTile checks.
#381 also matched in every patched batch.

Both ROMs ran on the same NTSC N64 with Expansion Pak, direct
SummerCart64 USB launch, four neutral controller responders and pinned
libdragon `e356bf3f56f7`. The patched ROM's SHA-256 was
`c3c9957393ce110780bf485491d2dff4be3cfc0fc3f08fdcae4a60cb04413828`.
The cold startup and all three shuffled batches had zero unexpected
results. Both initial warm `ALL` batches hit the documented #1144 mixed
immediate sample (`270318/270310/062`). The exact-ROM repeat matched
all 1,047 verdicts from cold startup to warm `ALL`, with zero unexpected
results in either batch. The unchanged baseline also recorded cold
differences in #558 and #1431.

The archive under the patched ROM hash retains both ROMs, the source
revisions, full USB transcripts and the per-ID comparison.

## Short LoadBlock owner and counter apertures

Two independent direct SummerCart64 boots on the NTSC Expansion
Pak console completed all 504 TMS1 visits per boot. Scanout is
stopped and the RSP is halted. Physical donors `001A4800` and
`001A4880` hold identical texels. The captured geometry is RGBA16
width 32 and DXT 256. All source, texture and surface guard checks
and the fresh IRQ acknowledgements pass.

Every independent terminal CURRENT observation is within +1…+36
Count of the END offer, in both LoadBlock and LoadSync/NoOp arms.
The last clear and first positive TMEM_BUSY samples place assertion
within +77…+109 Count in each real-upload profile. The NoOp arm
remains clear. The earliest terminal cursor is therefore distinct
from the observed owner assertion.

| Bytes | Donor offset | TMEM_BUSY clear, Count | Raw MI.DP, Count | Raw MI.DP load minus NoOp |
| ---: | ---: | ---: | ---: | ---: |
| 128 | 0 | +95…+133 | +118…+140 | +29…+73 |
| 128 | 128 | +95…+132 | +119…+153 | +30…+85 |
| 512 | 0 | +208…+241 | +246…+268 | +157…+200 |

The three signed differences between the 128-byte donor offsets
include zero for terminal CURRENT, owner edges and raw MI.DP.
At the nominal +88 cut, the independently sampled STATUS, TMEM
and CLOCK all share an opening at +92…+93 Count. In every
reciprocal hardware cohort, STATUS shows BUSY only for the load
and DPC_TMEM has gained 19 ticks relative to the NoOp. The paired
CLOCK difference is zero. The separate 512-byte cuts still show
BUSY at +197…+198 Count and retain 161 additional TMEM ticks there.

The NoOps add zero settled TMEM ticks in all visits. Of 336
128-byte loads, 310 retain 34 ticks and 24 retain 36. The remaining
two retain 80 and 84. Of 168 512-byte loads, 146 retain 190 or 192,
with other values from 198 through 246. The dedicated BUSY, CURRENT
and IRQ visits retain 34 for both short donors and 190–192 for 512
bytes. Higher totals occur in the one-shot tap visits. The narrow read brackets establish the progression
of the owner counter while the free-running CLOCK follows the
matched NoOp. They keep the longer raster workload as an independent
comparison.

The pinned ares and Mupen builds complete all 504 visits with
matching texture and guards. Both miss the BUSY ownership and
return zero TMEM increments in load visits. Mupen also misses one
CPU aperture. The same-build original #1467 selector retains its
separate, two-upload status control.

The TMS1 ROM is
`a6ad3ce06a7aeabc033dfa8fcf953aab352f204c2f0310f96ad500be840d268f`.
The archive for the scored ROM
`cd45c3d806e6b31085956fd97cb12d70d92d84ab7c8a107c58bc6d81bec62201`
preserves the separate observer apertures, distributions, raw
physical and native captures and handoff revision
`fa7a3064c88872142739dc18e724421885d8188e0816e56c92c5e69174f7b7ea`.

[Scope and decoder](../rdp.md#short-loadblock-ownership-and-retirement)

### CLOCK stamp cache placement

Two direct-console runs of the unchanged scoped ROM
`5734d16e112b92ef92ea5918278386eaa4107b0b92c85acfbfa18a256b0a7b87`
put the ordinary idle CLOCK close-to-END lead at eight Count.
The pre-offer snapshots of rows 125, 165, 205 and 406 share cache
index `0x440` with the CLOCK stamp line. Those rows take 26–27
Count on the repeat. Row 165 takes 38 Count and exceeds the
existing 32-Count guard on the first boot.

The sampler now loads the CLOCK stamp line in a preamble delay slot.
The repaired ROM
`e7e03b6920b66960227eef16e539c58cc3cb251dbc3fbaee93021cc0257cd938`
measures eight Count in all 504 visits, including the four aliasing
rows. The sampler PCs, programmed cuts and bounds match the original.
The original and repaired packets are retained with the DRP1
console archive under scope ROM
`836c78ad00898a035a0b201b71ba085207c8b39d86d05982d9a4201ddf5c79e7`.

## Short LoadBlock running clocks

[TMR1](../rdp.md#short-tmem-running-clocks) passed all 498 visits on
each of two independent direct SummerCart64 NTSC Expansion Pak boots.
Both used the same scope ROM
`595e9e1f23d1d16907db475dda4b95af37d13e2010f025f153d11813b48d9643`.
The addressed request SHA-256 is
`79e55031047e5af252f581bddb0032a229b256c8924944cac50fdaaa14316eac`.
The raw packets are
`e447a92f4e378fa4315561814cbf113173274ac4071a90c2ce15dba604ad9fbf`
and `00b43dbd9bd8491c64895c605fcbb418f6d438576c1226a330d448a801ea577f`.

The 512-byte +180 cut returns `0xb0` in both passes on both boots.
TMEM_BUSY remains set and CMD_BUSY is clear. At the reverse +197
cut, the two boots return `0xf0` and `0xb8` within the same
+194…+209 Count read bracket. Across the four cohorts, the last
positive CMD_BUSY cut varies from nominal +178 to +200 Count.
CMD_BUSY is clear at every later sampled cut in each cohort.
Among the 512-byte visits returning TMEM_BUSY, adjacent cuts show
12–16 GCLK changes per boot and launch pass.
Of 450 STATUS pairs, 401 overlap at the issue stamp across boots
and 21 of those return different raw status. The retained brackets
span 12–15 Count. The exact pulse period and final edge remain open.

Terminal CURRENT is already reached at the first sampled aperture
in all 16 independent terminal-cursor visits. Raw MI.DP arrives
later and separates the active lengths.

| List | END to raw MI.DP, CP0 Count | DPC_TMEM increment at nominal +197 |
| --- | ---: | ---: |
| LoadSync / NoOp / FullSync | 67–89 | 0 |
| 128-byte LoadBlock | 118–153 | 34 |
| 256-byte LoadBlock | 169–216 | 86 |
| 512-byte LoadBlock | 245–267 | 156 |

The guest checks the early terminal cursor, separate raw IRQ bands,
payload and untouched texels, data guards and ACK. Each active
length must show TMEM ownership, and each 512-byte pass must show
TMEM_BUSY with CMD_BUSY clear at a late cut. The NoOp keeps TMEM_BUSY
clear and adds zero DPC_TMEM ticks. GCLK pulse placement remains diagnostic.
The scored terminal CURRENT bracket must intersect 0–40 Count.
The raw IRQ brackets must intersect 62–95, 110–155, 165–210 and
242–273 Count for the NoOp, 128-, 256- and 512-byte lists.
The dense case takes 409.03–409.05 ms from first END to the last
settled observation. Default uses 96 representative visits.

On the same scoped ROM, the earlier sealed emulator pair under
lock `a6c6bf721e37e3015c22c6c42b88d17190628a3d52f5a7c4e51337708263bf1a`
completes all 498 visits on both engines. Both return settled STATUS
`0x80` at every active-list cut, with IRQ at +1…+28 Count in
ares and +15…+26 Count in Mupen across the active lengths.

Two more independent cold boots repeat all 498 visits on the combined
ROM with the SFR1 refresh-phase repair. The scoped ROM SHA-256 is
`79ee97592d8a7e199b99103e91a60dc1aa771f20e686bcbed296ef47a7c6eff1`.
Its raw packet hashes are
`9d293dc36d95877d63a43037da2c65b8c1d2056787ab99055a70f5db9e9f6625`
and `a47aad507b114389ddc336eddad8fe41080c7c5d7081e761789d600cc00cf6e7`.
All four +180 observations still return `0xb0` and all four +197
observations now return `0xb8`. Later positive CMD_BUSY cuts
still appear as late as +200. The new packets have 400 overlapping
STATUS issue pairs and 22 differing values in those pairs.
Both sealed engine replays of this exact scoped ROM reproduce
the active-list STATUS and raw IRQ discrepancies above.

The final integrated ROM SHA-256 is
`df3cd1057c796ae7a57a34490366e0b7d6731369bd0ce97f815fcc596fa4dd5c`.
Cold Default and same-boot warm ALL each report 1,396 rows with
256 expected skips and zero failures. The reordered 96-visit case
passes in 116.74 ms including overlay load and cleanup. The
final explicit dense replay passes all 498 visits. Its warm raw
packet SHA-256 is
`8ef3834a1395ab440fd530024d14aaa6f9f1015cb7186aa5d99b82b86380deb2`.
TMS1 passes all 504 control visits. The host suite completes 170
checks with nine optional skips.

## Short mapped FullSync retirement

Two direct SummerCart64 cold boots on the NTSC Expansion Pak console
passed all 40 SFR1 visits per boot. The sampler and command alignment
match TMS1. All 40 cross-boot opening brackets intersect. VI is
stopped, SP is halted, and AI, PI and SI are idle. Terminal CURRENT
and raw MI.DP use separate visits. Raw MI.DP clears on ACK in every
visit. The adjacent ACK and readback bracket spans 7–8 Count.

| Short mapped list | END to terminal CURRENT, Count | END to raw MI.DP, Count |
| --- | ---: | ---: |
| FullSync | +1…+36 | +54…+76 |
| NoOp, NoOp, FullSync | +1…+36 | +54…+76 |
| LoadSync, NoOp, FullSync | +1…+36 | +67…+89 |
| PipeSync, NoOp, FullSync | +1…+36 | +92…+114 |
| NoOp, NoOp, NoOp | +1…+36 | Clear through 1,024 |

In the launch-matched reciprocal visits, PipeSync delays raw MI.DP
by +16…+60 Count relative to the equal-length NoOp prefix and by
+3…+47 relative to LoadSync. The LoadSync-minus-NoOp interval is
−9…+35 Count. Both console boots resolve raw MI.DP after terminal
CURRENT for every FullSync list.

The sealed ares `e92585e4c2af` and Mupen `3c7c15f3b451` complete
all 40 functional checks. Their bare and NoOp-prefix IRQ brackets
overlap the console. Their LoadSync and PipeSync IRQs arrive
at +1…+28 Count on ares and +15…+26 on Mupen. Both yield a negative
PipeSync-minus-NoOp contrast.

The earlier calibration reproduced one late bare IRQ at +93…+114
Count on two cold boots. Two other cold runs put that visit at
+80…+101. The captured opening and poll cadence leave the cause
unresolved. The score requires at least three bare visits in the
ordinary bracket and retains a separate bounded late band.

The warm SFR1 control after the first TMR1 landing replay saw
LoadSync CURRENT at +39…+72 Count and raw MI.DP at +118…+140,
on separate launches. The exact predecessor ROM
`e22d5b06e9229ecdef0c7c0c644b31c927aaa719fd15c27c69916a6c12ae500b`
reproduced late LoadSync IRQs in five of eight repeats after TMS1.
The late brackets open at +105…+118 Count and all coincide with
a BANK change across the pre- and post-visit snapshots. The
candidate and predecessor retain overlapping pre-offer CLOCK and
END brackets. The BANK echo covers time on both sides of the live
observation, which leaves the precise interaction unresolved.

The repaired scope offers END 512–896 Count after an observed
RI_REFRESH BANK change. It verifies that the pre-offer BANK echo
matches the observed phase. The settled BANK echo may change.
The sampler, command layout, timing bands and reciprocal visits
are preserved.

The phase gate runs after instruction prefill. An initial scout
measured 849–1,063 Count between the prefill's preceding state
stamp and END, outside the proposed offer gate when alignment
ran in the caller. Moving the alignment inside the warmed sampler
preserves the END and observer PCs. The cold scout passes all
40 visits, and all nine warm repeats after full-suite execution
pass all 40 visits per repeat. Across the 36 warm LoadSync pairs,
terminal CURRENT falls within +1…+36 Count and raw MI.DP within
+67…+89 Count.

The scoped ROM is
`0c3b9ec82bad8b6cb100034ac430d2c19973d615453d65bfbca53d061dbc58c8`.
The archive for the scored ROM
`196985516249602bdd9fcc3db081ddc46b8b3a6109dd4fdc04e0022c52d20399`
retains the raw physical and native packets, the initial calibration,
and the complete qualification transcripts.

[Scope and decoder](../rdp.md#short-mapped-fullsync-retirement)

## Freeze during a short LoadBlock

TFR1 uses the TMS1 aligned 512-byte RGBA16 source, DXT 256,
LoadSync/NoOp control and COPY readback. VI is stopped, SP is
halted, and AI, PI and SI are idle. Each cold SummerCart64 profile
runs a reciprocal control block, then a matched pair with an active
transfer. The active FREEZE visitor is last.

The early FREEZE leaves TMEM_BUSY clear and the counter unchanged
through the held cuts. The upload asserts BUSY after thaw and
raw MI.DP appears +142…+166 Count after thaw in the calibration.
The early LoadSync/NoOp control takes +10…+34 Count. The sham
uploads have already completed at the late held cut.

The active FREEZE offer brackets near +140…+144 Count from END
come after a matched BUSY-positive observation. FROZEN and TMEM_BUSY
remain set together during the hold. Between held cuts around
+181 and +338 Count, DPC_TMEM gains 210 ticks. The matched sham
gains 52–68 and has finished by the second cut.

After thaw the active case shows terminal CURRENT and a clear FREEZE
bit. STATUS remains `0x0F0` and raw MI.DP remains clear
at the second post-thaw check, over 32,768 Count after END.
The counter continues to gain ticks in that interval. The
source and untouched framebuffer guards pass. The stalled
owner prevents COPY readback of its texels. The completed
lists retain the original TMS1 texture witnesses.

The STATUS comparison uses the complete measured read bracket.
One scored calibration boot had adjacent, disjoint opening brackets
with 12 Count of overlap in the actual reads. Both openings
remain available in the packet. The TMEM comparison uses the
overlap of opening brackets because the counter changes with time.

A calibration counter read at +455…+470 Count from END still saw
zero in one resumed early-freeze upload. Its completion had 190 ticks
and a fresh IRQ. The calibration moved both post-thaw cuts to +496.
A later audit reproduced a reverse-order STATUS sample before
TMEM_BUSY asserted on all three USB-selected profiles. It moved STATUS
to +528 and kept the counter at +496. Each fresh profile passed all
142 trials with TMEM_BUSY set at the new post-thaw STATUS cut in both
visits.

Both sealed reference engines complete the terminal IRQ profile
and deliver raw MI.DP while the active arm is still frozen.
They also report zero TMEM ticks. The physical result constrains
the measured aperture with its actual hold length.

The scored ROM archive
`6763a5b635c3b848253628ce690424604959dd79a525c20481c0b8b243135b46`
retains the three scoped ROMs, cold packets, calibration,
layout proof, sealed reference receipts, and full-suite captures.

[Scope and decoder](../rdp.md#freeze-during-a-short-loadblock)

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

[Fixture and decoder](../rdp.md#paced-loadblock-and-pipesync)

### Terminal timing by remaining prefix

The MTC1 integration exposed a cold #1464 reference failure
with the original observer and rendering guards intact. A
standalone candidate capture and a cold-batch snapshot both
saw the repeated 2 KiB NOP arm at 1,520 unread bytes just before
the final offer. The four later cursor contrasts still agreed.
The batch snapshot measured signed terminal contrasts of
+4,558…+4,702, +4,529…+4,673 and +4,529…+4,667 Count
in those visits. Its 1,760-byte visit measured +4,658…+4,793.

The v4 scoring reference uses +4,520 Count as the lower bound
for a visit with exactly that 1,520-byte backlog and a drained
single-upload prefix. All other terminal limits and the four
cursor checks use the v3 values. The raw packet format remains
version 3. The two timed routines retain their linked addresses,
with the same cut constants relocated by 64 bytes.

The diagnostic packets, original cold suite and corrected
qualification are retained in
`Accu64Validation/runs/ade069223ec93ce1270fd630e71cada1f974d55a4c1ab24763612f666eb20ab9/`.

### Refresh phase at START

A warm XDS1 landing run completed every #1464 data and schedule
check. The repeated 2 KiB PipeSync arm's extra unread bytes at the
last cursor cut were +1,384, +1,296, +1,456 and +1,384 across the
four passes. Its median was 72 bytes below the +1,456-byte floor.
Current main passed both batches with the same installed sampler.
An independent cold visit on the candidate also measured +1,296 at
the same read bracket as a low warm visit.

Two cold controls varied the launch age from the observed RI BANK
transition and preserved the END schedule and all four cursor
cuts. Programmed ages of 512, 1,024 and 1,536 Count produced
+1,456, +1,536 and +1,456 unread bytes on both boots. Moving only
the final CURRENT read earlier still produced below-floor visits.
The scored fixture now anchors each launch before START. The
four passes use programmed ages of 1,024, 512, 1,024 and 1,536
Count. Packet version 4 records the edge and opening. The cursor
and terminal reference bounds are unchanged.

### Final reverse launch at 896 Count

The first SAL1 warm landing gate observed +2,520 unread bytes at
the third 3,200-byte PipeSync cut, against the exact +2,544-byte
reference. Both arms opened at 1,282 Count after the falling BANK
observation. The passing controls opened at the same age and sampled
CURRENT in an overlapping aperture. The repeated arm advanced
three more qwords at that cut. The other cuts, terminal IRQ and
data checks passed.

The revised last reverse arm launches at 896 Count with the same
copied observer, cursor cuts and reference bounds. A direct cold scope
passed all 32 visits. A separate phase scout passed the last reverse
arm at 960 Count and exposed a separate 2 KiB check at 832 Count in
the earlier reverse pass. That earlier pass uses its existing 512-Count
launch age in the landing ROM.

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
[Fixture and decoder](../rdp.md#two-upload-end-spacing)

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
[Fixture and decoder](../rdp.md#transfer-size-before-the-second-end)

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
[Fixture and decoder](../rdp.md#tmem_busy-and-gclk-around-the-two-end-offers)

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

[Fixture and decoder](../rdp.md#two-rgba16-uploads-before-copy-readback)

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

[Fixture and decoder](../rdp.md#in-flight-loadblock-destination-redirect)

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

[Fixture and decoder](../rdp.md#paced-end-only-loadblock-redirect)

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
[Fixture and decoder](../rdp.md#short-width-one-rgba16-loadblock)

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

## Width-one 4 KiB LoadBlock holdout

Two independent cold NTSC N64 boots with EverDrive-64 X7 ran
standalone ROM `baf677c9c0e8081417609d9e45bb9f35ca58d765bf17e51c445b4aa3793edaba`.
All 96 trials passed full-TMEM COPY readback, source and frame
guards, DPC terminal states and ACKs. The aligned source
was `028800`. The shifted source was `028FC8`, with its first
2 KiB boundary 56 bytes into the transfer.
[Fixture and decoder](../rdp.md#width-one-4-kib-loadblock-holdout)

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
[Fixture and decoder](../rdp.md#tagged-tmem-readback-after-4-bit-loadtile)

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
[Fixture and decoder](../rdp.md#yuv4-loadtile-with-reversed-t)

## 4-bit LoadTile around a draw burst

Each of the four independently authored cartridges was run on two
cold NTSC N64 EverDrive-64 X7 boots. Both 4-bit streams and both
RGBA16 controls completed the full 928-byte extended range, painted
the burst and tail, and raised raw MI.DP. After ACK the fresh 56-byte
range painted its own marker and raised a second raw DP. Sources
and framebuffer guards were intact on all eight captures.
[Fixture and decoder](../rdp.md#4-bit-loadtile-around-a-draw-burst)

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
[Fixture](../rdp.md#draw-side-texture-use-at-fixed-end-offsets)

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

## SetTextureImage width during LoadBlock

ROM SHA-256 `a502298f43ad4c86215a3b87ae3b844ba8ffab4a098f205f580fedad786b6e65`,
source `77f8448`, ran on two NTSC N64 cold boots with Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Both 681-row batches
had 248 exact matches, 145 timings in range, 263 observations,
one expected fault, the known EverDrive #139 difference and 23 planned
skips. The targeted #1129 rerun also passed on each boot. Boot A supplied
all three verified optical packets. The #24 USB round trip measured
129 Count and #524 detected four controllers.
[Fixture](../rdp.md#settextureimage-width-during-loadblock)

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
[Fixture](../rdp.md#nonzero-dxt-texture-load-timing)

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
four controllers. [Fixture](../rdp.md#tagged-copy16-render-line-pitch)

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
samples is unresolved. [Fixture](../rdp.md#startup-tmem-readback)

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
[Fixture](../rdp.md#loadblock-history-before-loadtile)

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
[Fixture](../rdp.md#loadblock-history-before-loadtile)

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
START, END and FullSync. [Fixture](../rdp.md#multi-row-loadtlut-and-fullsync)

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
[Fixture](../rdp.md#tagged-tmem-holdout-for-the-steep-copy16-triangle)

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
[Standalone schedule](../rdp.md#texture-load-completion)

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

### CPU and resident RSP FullSync offers

Two direct SummerCart64 NTSC cold boots complete all 820 RFO1 visits
per boot. Both sealed emulator stacks also complete all 820. The mapped
qword, warmed CPU load and stopped VI settings are shared across the two
producers. The idle history leaves the first boot state idle and parks
later visits on an empty range. The second history drains and acknowledges
a PipeSync/FullSync predecessor. Every NoOp arm preserves a clear MI.DP.

| CPU-visible event | CPU END write, Count | CPU release of the RSP, Count |
| --- | ---: | ---: |
| END readback | by +18 | +4…+27 |
| Terminal CURRENT | +12…+36 | +17…+39 |
| Raw MI.DP | +57…+80 | +64…+81 |

The two CPU-visible RSP signals span +4…+27 Count. The release bracket
includes the RSP work leading to END, so the producer and history
contrasts also use the common END readback as a reference. All signed
terminal-CURRENT and IRQ contrasts relative to END readback include zero.

In all twelve resident CURRENT observations per boot, at instruction
slots 2, 8 and 16 after END, the RSP reads the start address `0x1a30c0`.
Its twelve separate STATUS visits read `0x1a8`. The independent later CPU
observations in those visits read `0x1a30c8` and `0x80` respectively.
At the earliest CPU CURRENT tap in the RSP-offer sweep, +1…+16 Count,
the console and selected ares still see the old cursor. Selected Mupen
already sees terminal CURRENT by +5 Count in all four visits, while
its resident reads still return the console values.

The live record uses fixed scratch with cache indices separate from the
sampler plan. In the earlier layout, raw rows 159 and 190 aliased the
plan's clock-stamp line and opened dispatch at +27 instead of +8 Count.
All 820 dispatch brackets on both corrected boots intersect +8…+22.
The compiler's implicit register lookup table also moved the neighboring
#1464 completion routine by 32 bytes in the earlier link. That ROM
failed #1464 in both full batches while its same-lease main control
passed. The lookup table now shares the RFO1 section. The existing #1464
trial and completion routines keep their original bytes and addresses.

The RFO1 cold mailbox ROM SHA-256 is
`27d495a7315cecfca239b851f6f9661b52ca908baa95599fdb166f737a30fc8d`.
The selected reference lock is
`f52cfb103d199e687c01e14807cc2120727d845b473a420e84bd69dc5fe9ae50`.
The integrated archive is keyed by ROM SHA-256
`b0e3c4b5971e32442f1ea13613f5fd582bbd86b4ce7b006778897bb52ece6b3f`.
[Fixture and decoder](../rdp.md#cpu-and-resident-rsp-fullsync-offers)

### Mapped FullSync after a resident RSP restart

RDO1 (#1467 parameter `06000003`) passed all 876 visits on
each of two scored cold direct SummerCart64 boots. Across the
fresh CPU START, CPU START with a sham BREAK, and RSP START
with BREAK, the old CURRENT was `0x1a3050` with the new START
pending. Each visit reused the drained primer, one FullSync
qword and a second resident worker at the original RFO1 sites.
All 36 resident CURRENT reads per boot see `0x1a30c0`, at
instruction slots 2, 8 and 16 after the RSP END.

| Observed transition | Count after the second clear-HALT |
| --- | ---: |
| CPU-visible END and the two SIG transitions | +4…+27 |
| Terminal CURRENT | +17…+39 |
| HALT and BROKE | +19…+46 |
| Raw MI.SP with BREAK IRQ enabled | +19…+39 |
| PIPE_BUSY clears | +52…+84 |
| Raw MI.DP | +64…+81 |

Every signed comparison among the three START routes contains
zero when referenced to the CPU-visible END bracket. The
terminal CURRENT contrasts span −45…+44 Count and raw MI.DP
−40…+40. These comparisons retain uncertainty in the independent
register reads. The SP signals preserve the END instruction's
program order while the CPU bounds external visibility.

The DPC load and dependency bracket is 12…13 Count on the final
scored boots. The unscored pilots span 12…15 Count.
The first positive SIG1 returns by +26…+27 Count. Both selected
emulators and the pinned Mupen shared-clock trial pass all 876
functional visits. Ares passes both timing grades. Selected
Mupen and the shared-clock trial return SIG1 by +16…+17 Count
and finish the sampled DPC read in 1…2 Count, missing both grades.
The shared-clock trial recovers all 24 terminal CURRENT
cohort overlaps across the two console packets, up from zero
on selected Mupen. CPU-visible END is already present at its
first tap, leaving the lower bound open. The early producer
and fast observer observations remain independently visible.

The scoped ROM SHA-256 is
`033711f112612572498679f4e8ecfc21cf94a386a6b2e225a235423be1d231c9`.
The selected lock is
`c6e731d1ac595ef3eca358238f20dad299e016a9866b7abcdf91c06c011b3de3`.
Raw signed and phase comparisons, the independent RFO1 holdout
and the historical shared-clock replay are archived under
integrated ROM SHA-256
`8cb839964248713ed8ce5bf5530ae7c7500507406b1b9f6d47f7c0e5cc6a2b77`.
[Fixture and decoder](../rdp.md#mapped-fullsync-after-a-resident-rsp-restart)

The rebuilt cartridge also passed the 1,205-row cold startup and
same-boot warm `ALL` gates with no unexpected results. The #1040
sampler now records the three reads entirely in registers before
writing them back. The neighboring #1157, #1158 and #1163
checks passed in both batches.

## Single mapped 3,200-byte LoadBlock clock

Two independent direct SummerCart64 cold boots passed all
96 visits of LBC1 on scope ROM
`ed2ce38e779eff2d678163bdfc5ebf05d204d329822e94e98d7f09bbe9253633`.
The NTSC Expansion Pak console used four neutral controllers
and the 900-cycle receiver. Both boots' measured offer
brackets intersect from +241 to +271 Count on halfline 192.
The list, surfaces and scan origin remain fixed across
scanout modes, with no drawing in the timed list.

These are signed upload-minus-mask bounds from the two
reciprocal sweeps on both boots. The DPC_TMEM column spans
all observer visits. The endpoint columns use their own
terminal CURRENT and raw MI.DP visits.

| Source | Bytes / DXT | H_START | DPC_TMEM ticks | Terminal CURRENT, Count | Raw MI.DP, Count |
| --- | --- | --- | ---: | ---: | ---: |
| `57d1c0` | 3200 / 103 | Closed | +1,288 to +1,296 | +945 to +1,167 | +854 to +1,064 |
| `57d1c0` | 3200 / 103 | Visible | +1,470 to +1,502 | +1,041 to +1,262 | +1,047 to +1,257 |
| `57d740` | 3200 / 103 | Closed | +1,294 to +1,298 | +944 to +1,165 | +853 to +1,064 |
| `57d740` | 3200 / 103 | Visible | +1,476 to +1,502 | +1,042 to +1,359 | +1,046 to +1,256 |
| `57d1c0` | 2048 / 256 | Closed | +820 to +824 | +561 to +783 | +471 to +681 |
| `57d1c0` | 2048 / 256 | Visible | +916 to +958 | +560 to +781 | +661 to +872 |

Visible minus closed adds +178 to +206 ticks at `57d1c0`
and +182 to +204 at `57d740` for the long upload. Holding
scanout fixed, moving the 3,200-byte upload from two pages
to three changes the paired TMEM difference by −2 to +6
ticks closed and −14 to +26 visible. These signed intervals
leave a small placement effect unresolved. At the first
sparse tap, all long-load STATUS visits report TMEM_BUSY.
The separate CURRENT visits are 784 bytes behind their masks.
Both sets reach the expected final cursor with a fresh
FullSync, and the clear and mask cases preserve the source
and surface witnesses.

Pinned ares `4fd6942` passed all 96 functional visits on
the exact scope ROM. All 96 native-to-console launch
comparisons intersect across the two boots. It reports zero
TMEM ticks for every upload, no early TMEM_BUSY, and early
CURRENT equal to the mask. The score is 1,430 ticks below
the visible long-load lower band. Its executable SHA-256
is `7a18db6d21670c1ad28ee36a36a1c1504f1a5197ee0636f71373f6c0b492c7dd`.

The SC64 raw packets are
`ce5e3761b27afb062a903b5c01c54f18fbd508f9764768515864485201709b68`
and `366e66d4c87f7cfc22e28407e72279ca1c598653d97a09a379517dd1328fb78a`.
The native raw packet is
`2fc8539266fd72cd853b81b2766334f19e91a747252ef339e4b30372b12f5d20`.
The scope ROM hash names the validation archive.

[Fixture](../rdp.md#single-mapped-loadblock-clock) ·
[Packet](../results.md#lbc1-single-loadblock-clock)

The original MTE1 selector passed all 96 visits on cold
holdout ROM
`1c7dbfc0a2c0b40bf2d1001028ea6ea711b0c82f8213d46c3d92c85a2b5558a9`.
Its packet
`0f3868edfe8ecc2296b3626ea7ad35922a76d5319ec14a791f47dbbc86ac84bc`
matches the archived launch and witness checks in all visits.
Each of the 32 terminal CURRENT and 32 raw MI.DP
candidate-minus-archive intervals contains zero. The linked
raster sampler images and installed offer and tap PCs are
unchanged.

The integrated Default ROM
`9310a4070b85cce9efb3ba147ebeca876b3ee058c36f526896e408cb4e55d63f`
passed all 1,242 rows on cold startup and same-boot warm ALL
with zero failures, unexpected skips or changed outcomes.
The strict #1157, #1158 and #1163 checks passed in both
generations. Host checks ran 133 tests with seven optional
skips.

## LoadBlock service with one early VI_CURRENT read

Both direct NTSC SummerCart64 cold boots passed all 64 visits of
LBL1 (#1510 parameter `0000000F`) on scope ROM
`14e4551e06cdfa321667d611be86143944397373dd4a0e25be1fb990f2ebdca6`.
An untimed LoadTile initializes all of TMEM in each visit. Raw MI.VI
brackets halfline 24 and halfline 192. The single
VI_CURRENT read at the early edge precedes the measured END offer
by 250,414 to 250,486 Count. The common END aperture at halfline
192 is +229 to +246 Count in both directions, intersecting the
LBC1 holdout at +241 to +246. The holdout passes all 96 visits on
the new build.

| Upload | Visible minus closed DPC_TMEM ticks | Terminal CURRENT, Count | Raw MI.DP, Count |
| --- | ---: | ---: | ---: |
| 3,200 bytes, DXT 103 | +190 to +202 | +82 to +302 | +88 to +298 |
| 2,048 bytes, DXT 256 | +106 to +118 | −15 to +205 | +86 to +297 |

The masks record zero DPC_TMEM ticks. Pinned ares `4fd6942` and selected Mupen core `36622d2d` pass all
64 functional visits with matched openings and record zero DPC_TMEM
ticks for both uploads. The earlier pilot, which uses the original
narrow TMEM primer, also compares the exact detached Mupen beam
treatments from manifest
`2f81860f8bfad735a7932e351d0be6daa4ef0c21246ad414dac83c0fbb00c573`.
The latched variant records 1,294 ticks in both states. The running
beam keeps 1,294 closed and gives 1,486 visible, a +192-tick
interaction. Both record zero for the short upload. Separate pilot
ROM and native receipts preserve that comparison.

The two physical raw LBL1 packets are
`4e706c9249f6d94feba390576fa5f6d8c7fb219b872acb1fee3491dec2c4fa84`
and `86b7d5005a6f74b0f6cd0e6fe831abb3c754c6ce3b7f8265f539cc60a5427efc`.
The scoped ROM hash names the validation archive.

The ROM used for the landing gate is
`4ac88d9b80947561da2c52f136efb2308e4949cf034ec24b01ebdad981fcfa5e`.
Cold Default and same-boot warm ALL each completed 1,242 rows with
1,016 passing results, 226 expected skips and zero failures. Verdicts
agree by ID, including the independent #1157, #1158 and #1163 checks.
The zero-failure gate skipped booting the prepared main control.

The controller rerun after an intervening #24 run exports 21,576 raw
bytes identical to USB across 52 optical chunks on four screens.
A separate forced compare timeout exports the same incomplete
21,640-byte mailbox over USB and optical.

[Fixture, controller option and decoder](../rdp.md#loadblock-with-stale-vi_current)

## LBH1 LoadBlock horizontal phase

Two independent direct SummerCart64 cold boots on the NTSC
Expansion Pak console pass all 576 visits of #2477 parameter 1.
All 576 corresponding END apertures intersect across the boots.
Both use the standard neutral-controller receiver and the isolated
4 Kbit EEPROM fixture. The scoped ROM is
`88b0ac6bf1a185ab4cd34db97f27b0e2e81d5ffe3925dbfa4f3ab2a87c0a1811`.
The raw packets are
`ba8b60c5fa170affb5fb085ce3fa88df15b0890643e097b15f477bc79b3fe8aa`
and
`4479e374eba215f69731c7f398d6005b388f860a4b7fcab515ac0634a5315224`.

The masks record zero TMEM ticks. With H_START zero, the long
upload consistently takes 1,288 ticks at +1680 Count and
1,354–1,364 at +2048. The short upload takes 820 ticks at
+2048 and 894 at +2496. These separately scheduled offers
exercise the two closed-service regimes for each upload length.
For the long upload, visible minus closed adds +176…+194
ticks at +456 and +34…+40 at +2496 in the scored ROM.
The earlier calibration includes a valid +22 late measurement.

The grade uses the absolute open duration at the short +52
and long +2496 boundaries because the signed difference magnifies
their measured variation. The absolute bands are 864–936 and
1,378–1,412 TMEM ticks. The long +2496 excess is capped at +56
ticks. The full sweep also grades the fall in long-upload excess
from +456 to +2496 on each reciprocal pass. Its 110–186-tick band
covers the 128–160-tick drop measured in the calibration series.
The packet retains separate Count apertures for CURRENT and MI.DP.

A finer diagnostic grid deliberately moved the END deadline
around the sensitive offsets with the list, source, primer and
H_START controls held fixed. On two cold boots, the long visible
upload took 1,390–1,402 ticks at +2440 and 1,412–1,422 at
+2512. The actual END apertures were +2445…+2462 and
+2517…+2534 Count respectively. The paired visible excesses
were +28…+40 and +50…+68 ticks. The same grid's short +44
case still produced both 872 and 906 visible ticks. At +60 it
produced 908–916. Advancing the offer isolates the two late long
responses in this grid. The short onset response still varies
within a single programmed deadline.

The compact case passed in 177.109 ms from USB RUN to TEST END.
An independent boot measured 177.122 ms, and a same-boot run after
test #24 measured 183.081 ms. The compact cold and warm packets
pass the same guest grade. The full landing gate runs through the
merge queue.

With matched END apertures, both native ares modes complete all
functional visits and fail Timing. At +2496 the rebuilt raster
port adds +90 visible ticks on both visits, and the default model
adds +192. Both hold the closed counter at 1,294 throughout.
[Fixture](../rdp.md#horizontal-phase-of-a-single-loadblock) ·
[Packet and signed comparisons](../results.md#lbh1-loadblock-horizontal-phase)

## Physical LoadBlock intake, TMEM and refill

Two independent direct SummerCart64 cold boots of LBI1
(#1510 parameter `00000010`) each pass all 720 visits on
scope ROM `c8d6ded1b837b22c023c1e3e27759d3410ee04b65aa3c28b7649f67d7070e74c`.
The masked commands and settled witnesses match the rebuilt LBL1 holdout.
The common halfline-192 END aperture is +230 to +245 Count.
The packet retains raw Count and VI stamps for each observation.

| Upload | H_START | First CURRENT | TMEM_BUSY rises | TMEM_BUSY falls | CURRENT above +240 bytes | Terminal CURRENT | Raw MI.DP |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 3,200 bytes | Closed | +11 to +48 | +66 to +112 | +978 to +1,072 | +1,090 to +1,131 | +1,252 to +1,360 | +1,252 to +1,357 |
| 3,200 bytes | Visible | +11 to +48 | +66 to +112 | +1,171 to +1,362 | +1,235 to +1,345 | +1,444 to +1,555 | +1,443 to +1,548 |
| 2,048 bytes | Closed | +11 to +48 | +66 to +112 | +651 to +752 | +730 to +771 | +868 to +979 | +867 to +972 |
| 2,048 bytes | Visible | +11 to +48 | +66 to +112 | +738 to +832 | +850 to +911 | +964 to +1,074 | +1,061 to +1,166 |

The brackets are CP0 Count after END. The matched masks cross
the first 240 bytes at +58 to +98 Count.
At the +64 gate, all upload visits have advanced CURRENT by 240 bytes,
with TMEM_BUSY clear and the counter delta zero. At +96, TMEM_BUSY
is set.
The closed long upload has a resolved gap of
+18 to +153 Count from the clear bracket to the observed refill bracket.
The probes are independent, with raw intervals retained for overlaps.

The physical packets are `6871b8f211018fd607c72dcb416e50b849a9f704f256aa63f739c473bd25cf69` and
`e77d1c1e92ac4a8b53827175dd8839bf9c183cf6d11e1027121808aa3a966421`.
The ROM digest names the shared validation archive.


The selected Mupen stack and the selected ares device code each
complete all 720 functional visits. Their visible short refill
is observed by +39 and +24 Count respectively. The ares packet
frontend uses a longer capture horizon. The original executable
and the longer-horizon copy produce identical LBL1 bytes.
All 16 native-to-console cohort openings intersect on each boot.

The tested Default ROM SHA-256 is
`b4efa198b5e89b9a16cc61e97ed518cbdda007ae99fe727adc036ac3fc56c241`.
Cold Default and warm ALL each complete all 1,310 rows with zero
failures, 241 expected skips and identical verdicts by ID.
The controller-selected rerun after #24 exports 242,048 bytes that
match USB through 33 Hue screens.
The forced compare timeout also exports all 242,112 mailbox bytes
identically through USB and optical.

[Sampler and raw decoder](../rdp.md#absolute-loadblock-intake-and-refill)

## RGBA16 coverage after a CPU framebuffer restore

Two direct SummerCart64 cold boots each pass all 32 CVR1 visits
(#1510, parameter `00000011`). The reciprocal visits produce identical
raw packets across boots. The 32-wide fixture samples pixel (11, 3)
at `0x5800f6`. The aligned restore pair starts at `0x5800f0`. Each arm
starts from the same visible `0805` words, and the restore leaves all
those visible words intact before the consumer.

| Restore of identical data | Partial seed consumer | Full seed consumer |
| --- | --- | --- |
| None | `b003` | `f800` |
| Uncached SD | `f800` | `f800` |
| Uncached SW | `f800` | `f800` |
| Uncached SH | `f800` | `f800` |
| Uncached SB at `0x5800f6` | `b003` | `b003` |
| Uncached SB at `0x5800f7` | `b003` | `f800` |
| Cached SW and line writeback | `f800` | `f800` |
| Eight-byte SP DMEM-to-RDRAM DMA | `f800` | `f800` |

The AA image-read consumer distinguishes the two original RDP seeds.
The full-width CPU restores, explicit line writeback, and this SP DMA
all produce the full-seed consumer result. The two byte lanes produce
separate outcomes. These results describe visible RGBA16 after the
consumer. Surrounding RGBA16 guards, terminal DPC cursors, raw DP
interrupts and ACKs pass. The SP restore reaches cursor `0x5800f8`
with HALT set and BUSY clear.

Scope ROM SHA-256
`eb9b7ecbfd7254df964b9f7805d96cd55674ba450f6cc06cd240beee674eebf3`.
Both console packets and the selected ares packet have SHA-256
`18a86fcf78d056fcc9ab787c5e05e0b86f766348d038864623f5c772bcce537f`.
The selected Mupen stack and the detached full-word store trial each
match 26/32 visits. The misses are partial-seed SH, partial-seed SP DMA,
and full-seed SB at the most-significant byte of the halfword, each in
both visit orders. Both Mupen runs agree on all SD and SW visits.
The selected component lock SHA-256 is
`063893e8eec8ab035f121a2ac33d840c2a71cac181a5e770bb5f6cb7c5c263bf`.

The tested full-suite ROM SHA-256 is
`438325d4d80177417c3ed8c4349029c8fc32e37365174b698aa3246e71333c1e`. Cold Default and same-boot warm ALL each complete 1,310 rows
with 241 expected skips, zero failures and identical verdicts.
A controller rerun after #24 exports all 3,760 bytes through USB and
3 optical chunks with identical decoded bytes. A separate
first-visit timeout exports the same 3,824-byte mailbox on both paths.

[Fixture and raw decoder](../rdp.md#rgba16-coverage-after-a-cpu-framebuffer-restore)

## IA16 DXT-512 LoadBlock intake

Two direct SummerCart64 cold boots each pass 720 LIA1 visits
(#1510 parameter `00000012`). Both IA16 sizes retain the original
LBI1 command placement and use their own matching no-upload masks.
The generated sources use 2 KiB offsets `0x690` and `0x238`.
Every actual cohort shares the halfline-192 END opening
+230 to +245 Count from the beam edge.

| Upload bytes | Scanout | First CURRENT | At least +240 bytes | TMEM_BUSY rise | TMEM_BUSY clear | Refill beyond +240 | Terminal CURRENT | Raw MI.DP |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,024 | closed | +11 to +48 | +43 to +82 | +68 to +99 | +386 to +433 | +418 to +458 | +580 to +690 | +579 to +684 |
| 1,024 | visible | +11 to +48 | +43 to +82 | +66 to +98 | +418 to +497 | +468 to +529 | +579 to +786 | +675 to +781 |
| 2,048 | closed | +11 to +48 | +43 to +79 | +83 to +130 | +484 to +737 | +732 to +792 | +868 to +978 | +964 to +1,069 |
| 2,048 | visible | +11 to +48 | +43 to +82 | +84 to +130 | +771 to +850 | +826 to +914 | +965 to +1,172 | +1,061 to +1,164 |

Intervals are CP0 Count after END. Both uploads and both masks read
exactly +240 at the programmed +64 cut, with TMEM_BUSY clear and
DPC_TMEM delta zero in separate samples. At +160 the live counter has
advanced 109 to 112 ticks in the short
upload and 89 to 90 ticks in the long upload.
No-upload refill lies at +58 to +98 Count. The closed 2,048-byte BUSY
clear bracket spans the programmed +480 to +720 tap gap. The scout
separately observed BUSY at +696 and clear at +784. Some matched clear
and refill brackets overlap.

| Upload bytes | Visible minus closed refill | Visible minus closed terminal CURRENT | Visible minus closed raw MI.DP |
| ---: | ---: | ---: | ---: |
| 1,024 | +11 to +110 | -110 to +206 | -9 to +202 |
| 2,048 | +34 to +182 | -13 to +304 | -8 to +200 |

The 2,048-byte minus 1,024-byte refill intervals are
+274 to +372 Count closed and +297 to +446
Count visible. These comparisons use the measured launch intersection
and each size's original source page phase.

Both native device stacks pass all 720 functional visits and show
zero TMEM ticks in both upload shapes. Refill beyond +240 is observed
at -2 to +24 Count on ares and +12 to +36
on Mupen. The diagnostic ares frontend only extends the packet field
cap. It reproduces the sealed LBL1 packet byte-for-byte.

Scope ROM SHA-256 `6d3097c7da5f94ed8197d47328535d2ac26fee453e8ff6ba45281f1c7d84de02`.
The physical packet SHA-256 values are `3b81f479d3da37e1a939bb0f2a1e032d9479a1700c19252157e40db691ce728d` and
`b445ef0ae93b1cbd606471b29c226a94c587c8bbf6f91cbf715538812ddeb071`. The exact native lock and signed per-visit
comparisons accompany the raw packets.

The tested full-suite ROM SHA-256 is
`4a9d82ece656a993bb2f602c4f08c33e4c53091d918baf4bb0a0cefa0cced7f0`. Cold Default and same-boot warm ALL each complete 1,310 rows
with 241 expected skips, zero failures and identical verdicts. #1128
passes in both batches. The original LBI1 scope passes all 720 visits
on this candidate with its original timing bands.

A controller rerun after #24 exports all 242,048 bytes through USB
and 33 optical screens with identical decoded bytes. A separate
first-visit timeout exports the same 242,112-byte mailbox by both paths.

[Fixture and raw decoder](../rdp.md#ia16-dxt-512-loadblock-intake)

### NZC1 no-Z CPU read contention

The two direct NTSC 8 MiB SummerCart64 boots of scoped ROM
`ce66aa5c61a02c1d58f4ce4cc98e32fbb237df1694afaa0e9b845449b34d41e4` each pass 160/160 visits and the guest timing checks. At the
open half-line 194, 384-Count arm, signed raw MI.DP delay is
+10,381 to +11,550 Count for the same-page
guard, +4,999 to +6,191 for the +2 MiB guard and
+4,999 to +6,192 for the +4 MiB guard.

The older #1510 parameter 1 holdout exposed a first-visit launch miss
of +224 Count on current main and +158 to +235 on the initial candidate.
Staging the sampler arguments and output buffer before release keeps
the original deadline and aperture checks. The diagnostic and final
combined ROM each pass all 64 older cadence visits.

The matched candidate `997153c01bd8ae848c0934ef182840877745552d1e118665b12600149f053ac9` passes cold Default and same-boot
warm ALL with identical outcomes. The full controller and USB/optical
packet checks match on both the ordinary controller rerun and the
first-visit timeout. The validation archive under `runs/ce66aa5c61a02c1d58f4ce4cc98e32fbb237df1694afaa0e9b845449b34d41e4`
contains the original ROM, ELF, raw packets, signed comparisons,
landing reports and handoff SHA-256 `2300431f5d48c757407c7132684f8eaa7611ded96d112d3cd9854deff2a109b9`.

### NZC2 same-region RDRAM guard pages

Two original NTSC Expansion Pak boots of scoped ROM
`ddacc9c0172abae22aab795ffdf4ccfe04329c4370bff8a82605715b786df405` pass 56 visits each. At half-line 194 with open H_START and
384-Count sampling, raw MI.DP moves by +11,536 to +13,087
Count for the preceding same-region page and
+11,915 to +13,086 for the farther page against the
register sham. The original color-page guard adds
+10,382 to +11,934 Count. The `+2 MiB` and `+4 MiB`
controls add +5,000 to +6,553 and
+5,384 to +6,552 Count.

The rebased candidate `0f3a708e3d95b59ec468d79d70b4af32d63c0b9374beaa41dc706193702edeb8` passes the original NZC1 scope,
cold Default and warm ALL, and the controller/USB/optical parity checks.
The validation archive `runs/ddacc9c0172abae22aab795ffdf4ccfe04329c4370bff8a82605715b786df405` retains the linked ELF, raw
captures, signed differences, and handoff SHA-256 `a065b3b2f04d4c2d5c4ba57324b1bc6dddacfe732fadba49818c6c47fbb1b2be`.

### NZC3 uncached no-Z read width

Two original NTSC Expansion Pak boots of scoped ROM
`baa74b88ab4e7d106bdfa522b780042e63c5391fb38c57b3d9f80112d857b8a1` pass 84 visits each. At half-line 194 with open H_START
and 384-Count spacing, LW at `0x3c91e0` on the preceding same-region
page delays raw MI.DP by +11,533 to +13,086 Count
over the register sham. LHU adds +11,155 to +13,086.
The matched LW-minus-LHU interval is
-391 to +772 Count. Terminal CURRENT has its
own visits and the empty mapped range has a fixed-count control.

The candidate passes the original NZC1 and NZC2 scopes,
cold Default and warm ALL, and USB/optical parity. The validation
archive `runs/baa74b88ab4e7d106bdfa522b780042e63c5391fb38c57b3d9f80112d857b8a1` retains the linked ELF, raw captures,
signed comparisons and handoff SHA-256 `7c1f32f40b3e3c2438859f58527a1eadff56845f76233bc375c9ef4afa20442d`.

## LCP1 mapped LoadBlock under CPU and SP traffic

[LCP1](../rdp.md#lcp1-mapped-loadblock-under-cpu-and-sp-traffic) passed
288/288 arms on each of two independent direct SummerCart64 cold boots
with an NTSC Expansion Pak and four neutral controllers. The scoped
cartridge SHA-256 is
`0690c30d951282c67d39a111a88c80ce6f6adeb4336ed39dc76a01da7a2ddaf3`.
The archive keyed by that hash retains both raw packets, the pilot and
extended-window captures, the exact ELF, and the native component pins.

The NoOp controls added zero DPC_TMEM ticks. The quiet 3,200-byte train
with warm CPU and local SP took 5,660–5,686 DPC_TMEM ticks. The pressure
contrast below subtracts each pressure arm's NoOp control and then the
warm/local upload-minus-NoOp result. All four reciprocal observations
for each row have intersecting END and SP release brackets.

| Pressure | 3,200-byte DPC_TMEM contrast | 2,048-byte DPC_TMEM contrast |
| --- | ---: | ---: |
| CPU clean refills | +1,882…+2,000 | +1,212…+1,236 |
| SP 320-byte reads | +1,638…+1,730 | +972…+1,072 |
| SP 8-byte writes | +144…+200 | +52…+138 |
| CPU refills and SP reads | +7,292…+7,474 | +6,170…+6,574 |
| CPU refills and SP writes | +2,216…+2,326 | +1,460…+1,512 |

For the 3,200-byte read crossover the quiet joint-minus-singles
interaction is +3,654…+3,772 DPC_TMEM ticks. Terminal CURRENT carries
+2,836…+3,890 Count of the combined pressure contrast. Raw MI.DP carries
+4,717…+5,450 Count in its own visits. The matched SP offer-marker and
BREAK brackets span all four mid-TMEM cuts with SP reads in each CPU
mode. The worker can be in its fixed runway between descriptors. This
places pressure inside the interval where DPC_TMEM accumulates and
leaves per-descriptor grant ordering unresolved. All 40 descriptor slots
completed in every physical arm with zero BUSY runway overruns. BUSY
was high in 30/32 physical SP-read first-marker samples.

Both selected references, under SM64 lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
passed the functional guards in all 288 arms. Both report 5,944
DPC_TMEM ticks across all 3,200-byte upload arms, zero across the
2,048-byte arms, and zero pressure contrast. The generated near and
resident TMEM copy witnesses agree with hardware. Their timing grades
remain out of range. The first-marker BUSY sample is high in all 16
SP-read visits in ares and clear in all 16 in Mupen.

The integrated ROM from `1b1f9d34` on `b5bf1156` has SHA-256
`72058e5c47935976c6114cd2c0cc25552561284f4d2f8422ff3726dc31822687`.
Cold Default and same-boot warm `ALL` each completed 1,325 rows with
zero failures and 250 expected skips. All inherited verdicts matched
the published baseline batches. The host suite ran 165 tests with
nine optional optical skips.
