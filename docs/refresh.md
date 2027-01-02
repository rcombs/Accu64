# RDRAM refresh and timing

[VI, refresh, and timing-state qualification](qualification/timing-state.md)

Cache-index timing (32–35), cache costs (700–763), refill costs
(781–795), and baseline CPU memory observations (900–947) use the
[bounded refresh guard](cpu.md#refresh-free-memory-baselines). Each scored
window excludes automatic refresh; accelerated refresh sweeps between
windows preserve memory contents. These are measurements under that
explicit contract, rather than native scanout/refresh conditions.

Cache and refill groups additionally use the
[quiet VI/HSYNC preparation](access-state.md): a long line while refresh is
disabled, followed by fast recovery sweeps. Index timing, baseline memory
observations and explicit refresh-contention groups retain their preceding
clock setup.

## Automatic refresh with zero vertical total

NTSC Default test #2418 compares VI V_TOTAL 0 and 525 with CONTROL
zero and automatic RI refresh enabled. It repeats the comparison at
H_TOTAL 1023 and 3093, with both LEAP values equal to H_TOTAL. The
four configurations run in forward and reverse order. The packet
records the inherited ELF-entry V_TOTAL from the boot probe, the
registers before the comparison and the restored state. The test
leaves RI_REFRESH untouched.

The fixed post-only sampler from #1230 brackets 17 observed BANK
changes in each visit. It keeps the raw RI words, elapsed Count,
timeout reason and consecutive edge brackets. The no-edge cutoff
is 200 µs at 1023 and 400 µs at 3093, with a 5 ms cap per visit.
The ROM requires
progress and scores the shortest witnessed gap against the respective
horizontal period. Polling can skip an opportunity, so longer gaps
remain in the packet. This measures BANK readback while the picture is
off. The RCP register definitions separate vertical, horizontal and
LEAP settings. [Nintendo RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Use `RUN 2418` and `RAW 2418` for RVZ1. Decode the raw packet with
`python3 -B tools/check_ri_refresh_vertical.py capture.bin --check`.
The decoder reports zero-minus-525 shortest-gap brackets for each
horizontal setting and reciprocal visit.

## CPU demand across a pre-field BANK edge

**#2467 RFH1** is an on-demand direct cold NTSC scope. Its first
profile inherits V_TOTAL 0, H_SYNC 2047 and the startup LEAP value.
It defers the first V_TOTAL write until after that profile. The
reciprocal visit repeats the zero-total setting after programming
525, preserving a distinction between inherited and rewritten zero.
The 3093 control programs both LEAP counts to 3093. The packet records
the ELF-entry vertical total, VI registers and CURRENT before and after
each profile, and the restored state. VI output stays off, the RSP and
RDP stay parked, and the fixture reads RI_REFRESH without writing it.
[Nintendo RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The warmed sampler waits on three observed BANK changes, then gates
the same `JR` at `0x801a6224` toward the expected next edge. The gate
uses 1,972 or 2,979 Count from the last read bracket's upper endpoint.
Visits cover both directions and reciprocal order, with a coarse sweep
from −96 through +64, two-Count steps near onset, and a late +144
control. The launch stamp precedes the branch. A Count read at the
target `0x801a4400` closes the instruction interval. A dependent `LW`
at `0x801a4410` then has its own opening and close. The worker retains
all timing state in registers through both intervals. RI polling
resumes after both closing stamps.

Every visit runs the same timed instructions. The four treatments
keep both lines warm, displace only the 32-byte target instruction
line, displace only the 16-byte data line at `0x001b2a00`, or take the
load from VI_CURRENT with the instruction line warm. The ROM checks
the before and after tags, return values, baseline intervals and
individual refill limits. Each witnessed near-edge refill also
retains the 42-Count upper limit against the earlier and later
controls. The peak-minus-baseline contrasts remain in the decoder
as observations of the realized refresh phase. The
underlying refill and Count behavior is described in the processor
manual. [VR4300 User's Manual §§11.3.2–3](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

The decoder retains the raw poll brackets and marks skipped nominal
periods. It projects the observed brackets from either side onto the
swept edge with a two-Count-per-period allowance. Samples lacking the
expected next observed transition remain available with their phase
uncertainty. Opening ages are for the CPU stamp, so any inference
about the RDRAM grant itself depends on the width of those brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rfh1.z64 2467
python3 -B tools/check_ri_refresh_field.py capture.bin
```

[Original-console qualification](qualification/timing-state.md#rfh1-cache-refills-before-the-first-vi-field)

### Clean cached load cadence before the first VI field

Cold #2467 selectors `0x21` and `0x22` run CFR1 in reciprocal
order. The fixture inherits H_SYNC 2047, V_TOTAL zero and the
startup LEAP and RI_REFRESH, and keeps scanout and DMA idle.
Each line contributes four aligned LW to consecutive words.
Each word takes 22 issued instructions, including its share
of pointer and loop control. An independent integer gap
separates each LW from its checksum consumer. The short
same-row and crossing arms start in the same 2 KiB row. The
crossing arm enters the next row after its fourth line.

The sampler flushes the exact target indices before warming
the instruction image. The warm arm touches every required
line at the same addresses. The cached train does no stores.
The ROM verifies tags, a last same-row primer, every backing
word and guard, the load checksum, and the final word. A
guarded DPC origin and three pre-launch BANK edges select the
opening. Both Count triplets recover elapsed CPU clocks, and
three post-train BANK edges test the local period through the
unobserved interval. BANK polling and sample stores stay
outside the timed train.

The sweep advances three Count ticks over a full inter-refill
spacing and includes both BANK directions. Short and later
cuts end at the same instruction PC. There are 96-line and
uninterrupted 256-line holdouts. A companion 256-line pass
replaces some ALU fillers with in-register witnesses of the
first LW return on lines 1, 2, 3, 32, 33 and 34. Each witness
resolves the Count half. The companion keeps the same demand
PCs and issued instruction counts. The warm and separated
quiet controls check its timing at all six openings. The
scope grades exact warm and verified pre-edge costs. The
active return shifts are retained with the physical phase
aperture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cfr-forward.z64 2467 21
python3 -B tools/scope_mailbox.py select accu64.z64 cfr-reverse.z64 2467 22
python3 -B tools/check_ri_clean_refill.py forward/mailbox.bin --check --clock
```

[VR4300 User's Manual §§11.3.2–3, cache refills](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

### Word-store cadence before the first VI field

Select #2467 with parameter 1 for VSC1. This cold scope inherits
H_SYNC 2047, V_TOTAL zero and the startup LEAP value. It closes
the horizontal and vertical output windows and leaves CONTROL
off. DMA stays idle and RI refresh remains enabled. Parameter 2
uses the same cold fixture at 32, 512, 1,024 and 2,048 lines.
Both scopes launch 128 or 1,024 Count after the rising read bracket
and repeat all arms in reciprocal order.

The copied image warms its complete instruction path and brackets
a falling and a rising RI BANK edge before the first SW. Each
16-byte line gets four SW instructions in two iterations. The five
instructions per iteration include an ALU operation in the branch
delay slot. Both arms use the same PC, data address and store values.
One starts with all 512 D-cache indices invalid. The other fills
them with dirty aliases one cache size below the destination in
the same 1 MiB region. From line 513, the stream can evict its own
earlier dirty destination lines in either arm. [VR4300 User's
Manual §§4.6.6–7](https://hack64.net/docs/VR43XX.pdf#page=111)
· [§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

The packet retains raw Count at entry to the store loop, at its
exit before SYNC, after SYNC and beyond the first uncached victim
readback. It brackets the RI read immediately after SYNC, which
executes as a NOP on the VR4300. The readback precedes the final
explicit writeback of the remaining lines.
The ROM checks every initial tag, the first and last resident
destination tags, the alias backing witnesses, the complete
payloads and both outer guards. Timing checks cover the 32-line
refresh regime, the absolute issue intervals, selected prefix
windows and the paired growth after both arms begin evicting their
own stores. The decoder retains individual prefix steps and signed
differences in Count.
[VR4300 User's Manual, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vsc1.z64 2467 1
python3 -B tools/check_vi_off_store_cadence.py capture.bin --check
```

[Original-console and pinned emulator qualification](qualification/timing-state.md#vsc1-word-store-cadence-with-vi-off)

### Dirty victim placement before the first VI field

Select #2467 parameter 3 for VSB1. Parameter 4 starts with the
reverse visit. Both are direct cold NTSC Expansion Pak selections.
They require the boot snapshot and live VI to agree on H_SYNC 2047,
V_TOTAL zero, and the inherited LEAP. Pixels stay off, DMA stays
idle, and RI refresh remains enabled. Default starts after VI
initialization, so these profiles require the cold selector.

VSB1 retains VSC1's +128 Count gate and both BANK edge brackets.
The cached target is at physical `0x406000`. The three congruent
victim regions start at `0x408000` in the same 1 MiB region,
`0x506000` in the next bank of the same 2 MiB device interval,
and `0x606000` in the next device interval. The test prepares
all five victim indices in both clean and dirty state. A
same-index store miss can allocate the target and leave the
evicted line in the VR4300 write buffer.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

The paired arms issue one SW per line or add three stores to
the just-allocated line. The allocating PCs and target words
stay fixed across each pair. One-line arms leave four resident
victims as controls. Five-line arms compare the tight schedule
with 128 independent NOPs between allocations. Separate
otherwise identical arms invalidate the I-cache line containing
the third allocator after warming. Two eight-word groups starting
at target byte 12 and byte 44 cover five lines in the split arm.

The sampler records the first store, final allocating store,
issue close and dependent uncached read of a fixed target-side
guard. It retains the first and final victim backing samples
before explicit cleanup, both RI edge brackets, and the initial
and resident D-cache tags at each index. The guest checks the
whole settled payload and guards, the absolute timing windows,
and the effect of placement after subtracting the corresponding
clean contrast. The decoder joins reciprocal visits by their
actual BANK-relative openings and retains the individual
dirty-minus-clean and placement contrasts in Count.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vsb1.z64 2467 3
python3 -B tools/check_vi_off_victim_banks.py --json capture.bin
```

[Original-console qualification](qualification/timing-state.md#vsb1-dirty-victim-placement-with-vi-off)

### Instruction refill inside a pre-field store train

Cold #2467 selectors `5` and `6` run DSR1 in opposite starting
orders. The test inherits H_SYNC 2047, V_TOTAL zero and LEAP with
pixels off and normal refresh enabled. It prepares all 512 D-cache
indices with either clean or dirty victims. The target begins at
`0x001b8400` and its first victim is 8 KiB away at `0x001b6400`.
Both are in the same RDRAM bank. Each allocation uses four cached
word stores at fixed PCs.

After 16 allocations, the warmed caller stamps Count and jumps
through a separate I-cache line. Both arms warm the whole worker
and execute one Hit Invalidate at the restart index ahead of the
BANK gate. The cold arm names the actual restart line and the
warm arm names an unmatched address at the same index. The two
arms execute the same restart instructions and return to the
same allocating stores. Independent visits close before the
first resumed allocation, after eight allocations or after 256.
A sweep around the next BANK edge uses the eight-line prefix.

The guarded DPC origin fixes the actual CPU/RCP opening. The
worker keeps the three Count triplets in registers through the
last timed instruction. It brackets BANK before the gate,
reads RI after the close and brackets the next observed toggle.
The short early visits finish within the same BANK aperture.
The ROM verifies pre- and post-window tags, displaced victim
words before the explicit flush, the final payload, guards, and
the installed instruction image.
[VR4300 User's Manual §§11.3.2–11.3.3](https://hack64.net/docs/VR43XX.pdf#page=281)
· [§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

The early brackets intersect for all four combinations of cache
states. The ROM grades the shared 16-line prefix and the
dirty-minus-clean difference of 339, 339 and 337 CPU clocks by
phase modulo three. The two short intervals grade the absolute
times and the following cold-minus-warm contrasts.

| Victims | Before the first resumed store | After eight resumed lines |
| --- | --- | --- |
| Clean | 51 | 57 |
| Dirty | 54, 54, 55 | 51, 51, 52 |

All times are in CPU clocks. The last two columns show the
phase-modulo-three pattern. The dirty penalty falls three clocks
between cuts, while the clean penalty grows six. This difference
appears before the next nominal refresh opportunity. The sweep
near BANK and the terminal 256-line timing remain observational.
Even at the same projected count of nominal opportunities, the
terminal penalty varies within a given opening phase. BANK
readback alone cannot identify individual refresh grants.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dirty-restart.z64 2467 00000005
python3 -B tools/check_ri_dirty_restart.py mailbox.bin --check
```

#### Terminal allocation cuts

Cold #2467 selectors `7` and `8` run the DSR1 cut ladder in
reciprocal starting orders. The same cached allocating SW runs
under the early BANK gate and all six DPC-relative opening phases.
Independent visits stop after 1, 2, 3, 4, 15 or 16 complete lines.
Two more visits stop after the first or second SW of line one.
These two arms replace the next SW and its successor with the
same branch and cursor advance. The Count triplet and zero-line
resume path are shared with the complete-line cuts.

Each cut runs with clean and dirty resident victims and with the
restart line warmed and invalidated. The ROM checks partial-line
payload preservation, the displaced victim and untouched backing
witnesses, and the unchanged BANK aperture. The triplets retain
the measured interval to the cut and through the restart. The
partials have equal branch overhead and differ by one store at
the original second-word PC.
[VR4300 User's Manual §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281)

The cut intervals below are in CPU clocks, by opening phase
modulo three. The second SW advances the cut by two clocks in
both victim states. The first complete line also has the same
interval for clean and dirty victims. Completing the second line
adds a dirty-minus-clean difference of 24, 24 and 22 clocks.

| Terminal cut | Clean prefix | Dirty prefix | Clean restart penalty | Dirty restart penalty |
| --- | --- | --- | --- | --- |
| First SW | 57, 56, 57 | 57, 56, 57 | 50, 50, 51 | 64, 64, 63 |
| Second SW | 59, 58, 59 | 59, 58, 59 | 51, 51, 51 | 62, 62, 61 |
| One line | 66, 65, 66 | 66, 65, 66 | 50, 50, 51 | 55, 55, 54 |
| Two lines | 113, 112, 114 | 137, 136, 136 | 51, 51, 51 | 54, 54, 55 |
| Three lines | 161, 160, 162 | 207, 206, 207 | 51, 51, 51 | 55, 55, 54 |
| Four lines | 209, 208, 210 | 278, 277, 277 | 51, 51, 51 | 54, 54, 55 |
| Fifteen lines | 737, 736, 738 | 1053, 1052, 1053 | 51, 51, 51 | 55, 55, 54 |
| Sixteen lines | 785, 784, 786 | 1124, 1123, 1123 | 51, 51, 51 | 54, 54, 55 |

The restart penalty is the invalidated interval minus the
warmed interval. The additional penalty with a dirty victim
falls from 12–14 clocks after the first SW to 3–5 clocks after
the complete first line. The complete-line penalty varies with
the cut and opening phase. The guest grades both absolute
intervals, the matched restart penalty, and the dirty-minus-clean
prefix difference. All four arms must have intersecting opening
brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dirty-restart-cuts.z64 2467 00000007
python3 -B tools/check_ri_dirty_restart.py mailbox.bin --check
```

#### First-refresh allocation admission

Cold #2467 selectors `9` and `0x0a` sweep one nominal BANK
opportunity in reciprocal starting orders. After 15 complete
lines, the warmed restart leads to the allocating SW at the
original store PC. Independent visits stop before that SW,
after it, or after completing its line and the successor line.
Two additional visits insert 24 resident NOP clocks after the
allocating SW. All tested stores retain their fixed addresses.

The six guarded DPC phases are crossed with the same early
no-crossing control for each geometry. The near gates step by
six Count ticks, centered separately for the clean and dirty
prefix costs. The first BANK read bracket and the next observed
toggle bound the nominal crossing. The worker reads neither RI
nor VI during the train or dwell. The ROM checks the D-cache
tags, partial-line payloads, evicted backing words and untouched
witnesses. The same Count triplets enclose each endpoint.
[VR4300 User's Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120)

The ROM grades the early prefix and endpoint times at each
guarded phase and checks that their opening brackets overlap.
The quiet cut-to-close times in CPU clocks are:

| Victim and cut phase modulo three | Before SW | After SW | After successor | After SW with dwell | After successor with dwell |
| --- | ---: | ---: | ---: | ---: | ---: |
| Clean, phase 2 | 9 | 57 | 116 | 81 | 140 |
| Dirty, phase 0 | 9 | 68 | 142 | 92 | 162 |
| Dirty, phase 2 | 9 | 67 | 142 | 91 | 161 |

The cut phase is reconstructed from the cut Count triplet and
the guarded DPC origin. The first allocating SW is scheduled
18 CPU clocks after the first cut tap. The grade uses that
offer and the realized BANK bracket. When the entire offer
age lies within 0–66 CPU clocks after the opportunity and its
cut phase has a quiet control, the ROM measures the excess
elapsed beyond that control. Adding the excess to the offer
bracket must overlap the release aperture of 72–96 CPU clocks
for a clean victim or 84–120 for a dirty victim. This constrains
delay relative to the opportunity while allowing uncertainty in
the sampled edge. A completed endpoint with no observed BANK
crossing and an offer at least 24 clocks before the opportunity
must have its quiet timing. The before-SW endpoint always has
the same nine-clock return.

The near sweep also reports crossings that straddle the boundary
or lack a matched quiet cut phase. In matched pre-edge bins the
allocating SW can return at its quiet timing while the successor
endpoint pays a delay. The dirty no-crossing dwell adds exactly
24 clocks at the allocating endpoint and 19 or 20 at the
successor, depending on cut phase. This shows overlap with
work carried forward from the allocating store. The measured
endpoints give when the CPU waits. Individual RDRAM transfers
remain observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 store-refresh-admission.z64 2467 00000009
python3 -B tools/check_ri_store_admission.py store-refresh-admission.bin --check
```

#### Paired terminal victim

Cold #2467 selectors `0x0b` and `0x0c` exercise the terminal
allocating SW with the same 15-line clean prefix in both arms.
The terminal cache line at physical `0x1b84f0` replaces the victim
at `0x1b64f0` in each visit. The dirty arm changes just that
victim's last word. Backing, tag and untouched-word checks still
cover the whole train. Independent visits stop before the allocating
SW, after it, or after it and 24 resident clocks.

The clean and dirty visits are adjacent within each lead, launch
phase and geometry. They use the same lead and original store
and restart PCs. Both visits retain the guarded DPC phase, opening
and cut triplets, and the observed BANK brackets outside the timed
train. An interior comparison uses the same realized cut phase
and prefix duration, overlapping offer ages, and complete offer
brackets inside 0–66 CPU clocks after the nominal BANK transition.

The quiet prefix lasts 737, 736 or 738 CPU clocks by opening phase
modulo three. Both victim states take 57 clocks from cut to close
after the SW and 81 with dwell. The before-SW return takes nine
clocks. The ROM grades those controls. The near-refresh report
keeps the signed excess and the projected release difference as
intervals derived from each visit's BANK observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 paired-store-refresh.z64 2467 0000000b
python3 -B tools/check_ri_store_pairs.py mailbox.bin --check
```

[Original-console qualification](qualification/memory.md#dsr1-paired-terminal-victim)

#### Late refresh plateau

Cold #2467 selectors `0x0d` and `0x0e` extend DSR1 with a clean
15-line prefix and clean terminal victim. Each boot runs both orders
across rising and falling RI BANK reference edges. Both use the same
stopped-video setup, six DPC-relative opening phases, prefix words,
cached SW at `0x801a630c` and terminal target and victim at physical
`0x1b84f0` and `0x1b64f0`. The falling image inverts the BANK-poll
branch at its original address. The Count gate and timed path are shared.
[VR4300 User's Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120)

The late leads retain independent visits before the terminal SW,
after it, and after it with 24 resident clocks of dwell. Each has a
quiet control at the same launch phase and reference polarity. The
raw packet records the actual opening, cut and close triplets, with
RI reads before the opening and after the close. The decoder
keeps shifted prefixes visible and reports signed tail excess only
when the cut phase matches its quiet control modulo three.

The ROM grades a 30-CPU-clock lower bound for clean-prefix returns
at leads 1560–1580 whose entire offer bracket lies 0–90 CPU clocks
after the projected BANK transition. At leads 1576 and 1580 it
grades exactly 30 extra clocks when the entire bracket is 20–90.
Each polarity and both store endpoints require a valid late
bracket. The grade uses the realized quiet prefix and cut phase
as prerequisites and leaves the frequency of late brackets
observational. The before-store endpoint always takes nine clocks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 store-refresh-plateau.z64 2467 0000000d
python3 -B tools/check_ri_store_plateau.py mailbox.bin --check
```

#### Spacing before the terminal store

Cold #2467 selectors `0x0f` and `0x10` run the 15-line clean prefix and
one allocating SW in reciprocal orders with the rising BANK reference.
Each selector takes about 1.8 seconds on the original NTSC console and
requires the pre-field cold fixture.
The code moves 0, 12, 24 or 48 CPU clocks from before the prefix to
between the warmed restart and the terminal SW. Both delays enter a
single warmed NOP runway, and their sum stays at 48 clocks. Moving the
delay advances the prefix opening and keeps its DPC phase and the
predicted terminal opening fixed. A preceding refill can still shift
the terminal opening through its actual delay.

Each spacing uses the original SW and restart PCs at `0x801a630c`
and `0x801a6700`. The second placement redirects just the terminal
SW from physical `0x1b84f0` to `0x1ba4f0` in the same bank. The
8 KiB displacement keeps the D-cache index and the clean terminal
victim while changing the relationship to the preceding row.
Both destinations and the complete clean prefix are seeded before
warming. The ROM checks the replacement tags, fixture words and
untouched guard words after the return.

Every arm retains the opening and prefix cut Count triplets, a
Count tap in the runway exit's delay slot, and a closing triplet.
The offer tap occurs two clocks before the SW through the same
resident path. Zero spacing retains the 18-clock cut-to-SW schedule
of the late plateau. RI reads bracket the outside of the train.
The ROM checks the cut-to-offer interval on every visit. Each group of
eight arms must have a common predicted SW opening relative to the
measured preceding BANK marker, accounting for measured prefix stalls.
The quiet leads require the original 736–738-clock prefix, depending on
opening phase, and a terminal interval of 57 clocks for the original row
or 64 clocks for the displaced row, after removing the deliberate gap.

The phased checks use the whole BANK bracket. The prefix must stay
quiet if its predicted cut is at most 36 clocks after BANK. It must
show 36–96 extra clocks when the whole predicted cut bracket lies
54–144 clocks after BANK. The SW uses its observed offer bracket, so a
delayed prefix can still have a released terminal store. A terminal
offered at least 90 clocks after BANK must return to quiet timing,
with one clock allowed for the displaced row after a prefix stall.
For quiet prefixes in the refresh window, the terminal bound combines
the BANK release aperture with a residual floor of 30 minus the gap,
clamped at zero. The decoder retains the individual brackets and
reports separate prefix and terminal excess. The fitted phase and the
precise location of the prefix transition are diagnostic.
[VR4300 User's Manual §§4.6.6–7](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 terminal-spacing.z64 2467 0000000f
python3 -B tools/check_ri_store_spacing.py mailbox.bin --check
```

### Preceding refill placement with a fixed terminal store

Cold #2467 selectors 17 and 18 retain the DSR1 store at
`0x801a630c` and restart at `0x801a6700`. The first fourteen
lines remain at the original addresses and open the terminal store's
2 KiB page. A path of twelve CPU clocks then redirects the next
four-word store to one of three treatments. All treatments use the
same instructions. The terminal store always allocates at physical
`0x1b84f0` with a clean victim.

| Preceding store | Physical target | Starting tag |
| --- | --- | --- |
| Local refill | `0x1b84e0` | Clean victim |
| Other-region refill | `0x2384e0` | Same clean victim |
| Resident store | `0x1b84e0` | Clean target |

The other-region address keeps the cache index and the 2 KiB
page offset. On the qualification console it changes both the
1 MiB bank interval and the 2 MiB device interval. The scope
retains the prior local page access in every arm. Each treatment
checks the primed tag, the complete replacement tags, written
words and untouched guards. The VR4300 allocates a cache line
on a word-store miss. The resident arm executes the same four
stores against the preloaded line.
[VR4300 User's Manual §§4.6.6–7](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[§11.3.2](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=280)

The selectors cross zero and 24 CPU clocks of gap with all six
guarded DPC opening phases, both BANK polarities and reciprocal
visit orders. Quiet calibration advances the launch gate by the
fixed routing cost and compensates for the placement's quiet prefix
cost to bring the predicted terminal openings together. The packet
retains each actual terminal offer, the Count triplets, and the
opening and closing RI brackets. It measures the complete prefix
and the terminal interval separately. The decoder compares
unchanged prefixes at overlapping realized terminal ages and
reports the remaining terminal phase difference.

The 24-clock resident treatment scores the released terminal only when
the entire offer bracket lies at least 96 CPU clocks after BANK. It
checks 57 clocks after removing the gap, or 58 at cut phase 1 modulo
three. An earlier bracket can still include the release edge. The
exact no-refresh control and zero-gap resident bound apply separately.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 preceding-refill.z64 2467 00000011
python3 -B tools/check_ri_penultimate_bank.py mailbox.bin --check
```

[Original-console qualification](qualification/memory.md#dsr1-preceding-refill-placement)

#### Clean store prefixes across consecutive refreshes

Cold #2467 selectors `0x1d` and `0x1e` run the DSR1 two-refresh
sweep in opposite orders. It uses the inherited stopped VI with
`V_SYNC=0` and `H_SYNC=2047`. A fixed warm loop issues four SWs
per 16-byte cache line starting at physical `0x1b8580`. The
first forty lines occupy one 2 KiB row and the rest occupy the
next row. The sampler clears the tested D-cache indices
before warming and checks the installed target tags and original
backing values before flushing. Independent prefixes stop at
the same closing PC, near each collision and at line 144.

After anchoring a rising or falling BANK edge, the sampler opens
two rows in every physical bank as in RRG1. It primes the first
stream row and the two donor rows at `0x4a6200` and `0x5a6200`.
Matched uncached reads or a same-word write select clean history,
an even dirty bank, or an odd dirty bank. Separate setup visits
verify the dirty mask and its clearing after each of the next two
edges. The measured stream has register-only preparation after
the donor access and writes its timestamps after the closing tap.

A settled DPC response defines the two opening phases, covering both
Count halves at one CPU/RCP residue. Local grids spaced in multiples
of three opportunities align the planned openings at each stepped
launch age. Independent
ROS1 marker visits provide the strobe intervals and the measured
divider bounds. Held-out marker reads check that fit. Active
prefix timings do not enter either clock fit.

The ROM checks each exact quiet duration. For an active prefix,
the predicted first refresh wait shifts the subsequent load offers
before the second strobe is applied. The model uses 54 RCP slots
for a clean group and 56 for a group with a dirty donor. It tests
each feasible pair of strobe slots against the common divider
interval and accepts the individual durations that pair predicts.
The ROM rounds the clock intervals outward to half CPU clocks. The
decoder also retains the fractional cutoff fit and reports differences
between its predictions and those at the scored resolution. Later cuts
are compared with independently stopped first-edge prefixes at
compatible slots.
[VR4300 data cache, §§4.6.6–7](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 two-refresh.z64 2467 1d
python3 -B tools/check_dsr1_two_refresh.py mailbox.bin --check --json visits.json
~~~

[Original-console qualification](qualification/memory.md#dsr1-clean-store-prefixes-across-two-refreshes)

#### Cold full-line store stream through dirty replacement

Cold #2467 selectors `0x1f` and `0x20` run DFS1 in opposite
visit orders. The direct-boot quiet VI fixture keeps automatic refresh
enabled. The fixed image starts at `0x801a6000`, with the entry at
`0x801a6400` and the loop at `0x801a6440`. The launcher fills the
instruction cache for both entry variants and invalidates only the
entry line for the cold variant. The loop remains warm in both.

The loop starts with an empty data cache and stores four words at
offsets 0, 4, 8 and 12 of each 16-byte line, beginning at physical
`0x220580`. The last store is in the counted branch's delay slot.
Each visit uses the same code and stops at 32, 511, 512, 513, 1,024,
4,096 or 8,192 lines. The first row boundary follows line 40, the
first dirty replacement is line 513, and the uninterrupted 128 KiB
holdout ends in the 65th 2 KiB row. The terminal timestamp follows
the final SW. A second triplet follows SYNC. The final 512 dirty
lines may still reside in cache after SYNC, so the fixture checks
their tags and backing values before explicitly writing them back.
After writeback it checks every word and the untouched guards.

The sampler scrubs two rows in each bank and records the clean mask
before reading the seeded guard at physical `0x220570` in the first
stream row. The guard read is the last data access before the entry
and store stream. The fixture records the prior BANK bracket and
gates the opening against the settled DPC origin, using phases 1
and 4 to cover both Count halves at the same CPU/RCP residue.
The first of each adjacent warm/cold pair uses its fresh BANK
anchor. The second projects from that anchor for at most 768
opportunities within the 64-Count grid guard. A projection outside
either bound uses the second visit's fresh anchor. The launcher
rounds the resulting opening to its requested DPC residue.

Independent ROS1 visits outside the timed interval train a strobe
clock for each BANK group, with every fifth marker withheld.
The stream's BANK anchors label its first opportunity and identify
its polarity. Each fit retains an interval for that opportunity
relative to the opening. The shifted lead repeats both entry
treatments at 511, 512, 513 and 8,192 lines with independent
setup and launch, for 144 total visits per order.

The ROM checks cold and warm entry times, terminal-to-drain time,
and the exact 32-line quiet duration when the entire projected
strobe interval follows the drain. The shifted opening places an
opportunity inside the 32-line control. The long-prefix durations
and their projected opportunity counts are observations. The host
compares forward and reverse visits with matching Count half, DPC
residue, BANK polarity, entry treatment and cut. It also compares
adjacent warm/cold visits and independent same-entry repeats in
each boot. It reports first-strobe apertures, their maximum
separation, and any common RCP slots.
[VR4300 data cache, §§11.3.2–3](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 full-forward.z64 2467 1f
python3 -B tools/scope_mailbox.py select accu64.z64 full-reverse.z64 2467 20
python3 -B tools/check_ri_dirty_full.py forward/mailbox.bin --reverse reverse/mailbox.bin --check
```

[Original-console qualification](qualification/memory.md#dfs1-local-launch-grid-and-independent-repeats)

#### Full-store refresh crossover

The on-demand DFS1 selectors `0x23` and `0x24` sweep the 8,192-line
cold-entry stream in reciprocal order. Selectors `0x25` and `0x26`
cut the same uninterrupted body around the first two refresh
opportunities, at 511, 512 and 513 lines, and at 4,096 and 8,192 lines.
Selectors `0x27` and `0x28` repeat the phase-4, 765-Count opening
with independent cuts between 128 and 8,192 lines. Selectors `0x29`
and `0x2a` keep that opening and cut at 207, 287, 367 and 447 lines,
between the 128- and 511-line references. Each bank also has the
original warm and cold 32-line quiet references.

The menu path crosses an empty VI field and stops scanout before
installing the zero-total geometry. Cleanup restores the saved VI
registers. Each stream launches from its own BANK bracket.
Phases 1 and 4 share the same RCP residue, and leads advance in
three-Count steps. The decoder groups visits by the measured
fractional strobe apertures, preserving uncertain RCP slot intervals.
It projects through the last opportunity using independent ROS1
markers, retains the actual post-drain BANK bit and its read bracket,
and reports the possible opportunities consistent with that bit.
There are no interior observations in the SW loop. The terminal
families are observational. The ROM checks the launch and marker
references, entry and drain timing, quiet duration, tags, and data.

Send `RUN 2467 00000023` followed by `RAW 2467` through the ordinary
menu. Decode the capture with `tools/check_ri_dirty_full.py --check`.

#### First dirty eviction in a mixed train

Cold #2467 selectors `0x13` and `0x14` sweep the first dirty
replacement in a train that starts with fourteen clean allocations.
Each prefix line uses all four stores from the warmed DSR1 loop.
The next two victim indices are primed clean, dirty at the penultimate
line, or dirty at both lines. The targets are physical `0x1b84e0`
and `0x1b84f0`. Their primed victims are at `0x1b64e0` and
`0x1b64f0`. All arms use the same allocating SW at `0x801a630c`.

Separate visits stop before the penultimate SW, immediately after
that allocating SW, or immediately after the final allocating SW.
Only the final cut completes the three remaining stores on the
penultimate line. Each visit records a Count triplet at the opening
and closing of the resident store path. The RI reads bracket the train
from outside it.

The quiet pre-field fixture fixes the starting video state and gates
all six opening phases against the in-fixture DPC origin. The
reciprocal selectors exercise both BANK directions. After the
interval the ROM checks the cache tags and reads the old backing
words before its own cleanup flush. It then checks the written
words, the untouched guards and the dirty victim writebacks.

The ROM compares the measured BANK-relative opening brackets across
the nine arms at each gate. Quiet cuts check the exact time for each
CPU phase. A dirty penultimate victim leaves the first allocating
SW's quiet cut unchanged and adds 13 CPU clocks at the next allocating
SW. A dirty final victim leaves that quiet cut unchanged. During the
sweep the ROM requires quiet timing if the entire projected quiet
closing bracket precedes BANK by at least 16 clocks. When that bracket
lies within +42–244 clocks, it requires 36–96 extra CPU clocks. The
individual transitions between these regions remain in the capture.
[VR4300 User's Manual §§4.6.6–7](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dirty-eviction.z64 2467 00000013
python3 -B tools/check_ri_mixed_eviction.py mailbox.bin --check
```

##### Matching the phase before the first eviction

Cold selectors `0x15` and `0x16` run the same masks, cuts,
addresses and six guarded DPC opening phases. The first arm
in each nine-visit group sets a common clock reference from its
previous BANK bracket. Each later arm independently polls RI
and selects the nearest 1,972-Count step from that reference.
The ROM checks the measured BANK polarity and bounds the distance
between the projected step and each arm's independent bracket.

The initial Count-half gate fixes the wait on that clock. The
existing DPC phase selector then chooses the same opening phase
for every arm in the group. Its phase choice leaves at most four
CPU clocks of relative opening spread. The ROM scores that
spread independently of store latency and keeps the original
quiet and loaded per-cut timing checks. The timed path retains
the original instructions and the RI samples stay outside it.

The packet keeps the projected reference and each arm's actual
precondition and BANK brackets. The decoder lists each before
cut's planned close against its own BANK observation and the
common clock. The matched comparison can distinguish a group
straddling the first wait from spread among visits already in
that wait.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 eviction-phase.z64 2467 00000015
python3 -B tools/check_ri_mixed_eviction.py mailbox.bin --check --phase-cohorts
```

##### Repeated dirty replacements after a clean prefix

Cold selectors `0x17` and `0x18` execute the same matrix in opposite
orders. The warmed loop makes four cached stores per line. A counted
branch advances the stream, with the fourth store in its delay slot
even on the last line of a prefix. Separate visits cover 7, 8, 9, 10,
12, 16 and 24 lines. All-clean, eight-clean-then-dirty and all-dirty
histories use the same load and store addresses and instruction PCs.
Each ring stays within one 2 KiB row. The fixture primes each row with
an uncached guard read in victim-then-demand order after writing the
opening reference.

The guarded DPC origin resolves the CPU/RCP opening phase. The test
samples Count halves 0, 2 and 4 of the six-half-clock grid, covering
each phase modulo three. It uses both BANK polarities, a quiet lead
and nine leads around the transition window. No RI polls, trace
stores or other data accesses interrupt the store stream. Separate
Count triplets mark the terminal cut and the return from SYNC. The
ROM checks resident tags and the victim backing markers before its
explicit cache flush, then checks both rings and their guards.

The ROM checks the opening spread within each group and the exact
terminal and drain times for quiet visits. It applies the quiet
checks on the early flank when the entire projected BANK bracket
starts at least 16 CPU clocks after the predicted quiet drain.
Crossing outcomes remain in the packet. The decoder reports the
first sampled prefix with a quiet-relative delay and compares
histories at the same measured opening phase, with overlapping
projected BANK brackets and at most four CPU clocks of grid skew.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dirty-transition.z64 2467 00000017
python3 -B tools/check_ri_dirty_transition.py mailbox.bin --check
```

[Original-console qualification](qualification/memory.md#dsr1-repeated-dirty-replacements-after-a-clean-prefix)

#### First dirty write and clean successor

Cold #2467 selectors `0x19` and `0x1a` sweep an isolated word
store to physical `0x1b8400`. The cache contains the congruent
victim at `0x1b6400`. That victim is clean or dirty. The next
victim line is clean in both arms. A clean demand to `0x1b8440`
opens the incoming row before the timed sequence. The same
first SW at `0x801a6400` is followed by an immediate Count
triplet or by a single allocating SW to `0x1b8410`. The pair
has two independent issue slots plus zero, 32, or 64
additional CPU clocks. The resident image controls the suffix
through the closing triplet.

VI stays in the quiet 2047-H_SYNC pre-field configuration
through the complete reciprocal schedule. The sampler takes
three RI transition brackets before the primer and three
after the timed cut, plus an initial post-close RI read.
Each transition keeps the previous and next raw reads with
their Count stamps. The launch uses the last pre-transition
midpoint and records the DPC-relative phase and both Count
halves. The dense sweep advances one Count per requested
lead and runs from either BANK polarity. The far quiet
controls explicitly select phases 0, 2, and 4. A separate
late control places the next expected opportunity beyond the
two-store cuts. Tag and backing witnesses distinguish the
single dirty replacement from the second clean allocation.

The ROM grades exact phase-specific quiet costs and the late
quiet plateau where the entire local BANK aperture falls past
the quiet closing. The local projection derives its period
bounds from the six observed transition brackets. The decoder
fits a continuous grid over the timed block and tests it
against the last post-transition bracket of every visit.
BANK parity is recorded separately from elapsed opportunities.
The active delay shelves stay diagnostic where brackets span
more than one possible timing regime.
[VR4300 User's Manual §§4.6.6–7](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=111) ·
[§12.5.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=304)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 single-dirty.z64 2467 19
python3 -B tools/check_ri_dirty_single.py mailbox.bin --check
```

#### Independent BANK clock for repeated dirty writes

Cold #2467 selectors `0x1b` and `0x1c` measure the original
four-SW loop at `0x801a6300` and reverse the order of the whole
schedule. Both start from the guarded 2047/0 pre-field video state.
The VI configuration stays fixed and CP0 Count runs through both
BANK blocks.
The two treatments use the same cached demand addresses and either
clean victims or eight clean victims followed by dirty ones. The
separate visits stop at 9, 10, 11, 12, 13, 16 or 24 lines. Each
visit verifies the actual DPC opening phase 4 and its Count half.
Requested leads run from 1,660 to 1,732 Count in three-Count steps,
with a +192 Count quiet matrix.

Version 15 runs the clean and mixed shots for each prefix in adjacent
visits. The first shot supplies a new scheduling origin from its
observed BANK transition. The second shares that origin for at most
32 opportunities. Both retain the existing ±64 Count launch check
against their own observed BANK transition. The ROM preserves the
phase gate, actual Count halves, both launch brackets and the local
origin in the packet. VI and Count run continuously across pairs.
The nominal 1,972-Count interval schedules only the short projection.
At ±500 ppm its contribution to error over 32 opportunities is less
than 32 Count. CP0 Count's half-rate and rollover are described in
the [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164).

The original image retains its pre- and post-BANK reads and both
terminal and SYNC triplets. Its timed window contains only the
warmed store instructions and stamps. Between pairs the
independent ROS1 image reads RI_REFRESH in its fixed load slot.
It walks offsets from −48 to +12 CPU clocks relative to its own
forecast. These offsets are permuted over the full sweep across
all three CPU/RCP residues. The packet retains all seven neighboring
transition brackets, the timed value, its raw stamps and the two
later BANK reads. The marker trace uses uncached scratch through
the final tag check. The store worker prepares and warms its own
cache state after each marker.

The decoder indexes candidate opportunities from signed Count gaps.
It fits one period and epoch in each boot, withholds transition
brackets, then checks whether the entire collection admits a common
clock from raw observations across pair boundaries. Old and new reads
constrain the CPU-visible cutoff for each BANK polarity and residue.
Withheld reads test these
cutoffs. The cutoff interval describes the register witness, and
the raw transition projection retains wider uncertainty about
refresh. In the clean and mixed comparisons, subtracting launches
on a common clock cancels the epoch. The output carries the
remaining launch difference, the matched prefix, and each signed
quiet-relative terminal and drain delay.

The ROM scores the exact quiet matrix and the conservative early
flank using local witnessed BANK brackets. It scores common-grid
opening spread and the functional witnesses in every visit.

The version 15 host check also scores every terminal span. It
uses each ROS1 marker's return time, returned BANK bit and later
BANK confirmation to select a register-strobe interval. The
checker finds the feasible period and epoch range for each boot
from the common interval constraints. It tests every fifth
scheduled marker against the training clock before using all
markers to project the store openings. The projection retains
the full feasible period range. The RAM timings and the drain
stamp stay outside the reference fit.

For the phase-4 opening, let `E` be the projected edge in
half CPU clocks relative to the opening stamp. The refresh
slot is `ceil((E - 1) / 3)`. Clean demands use slots
`31*i` and retain the previous parcel for 12 slots. After
the ninth demand, the mixed path puts the victim write at
slot 27 and the next demand at slot 40 relative to the start
of a 47-slot turn. The last demand is at slot 288 for ten
mixed lines and 335 for eleven. Refresh can delay the
terminal when it reaches that demand's slot. The succeeding
slot already has the quiet terminal span.

For the next victim or demand, the model adds 54 slots
from the later of the refresh edge and the previous service
end, then subtracts that operation's scheduled issue slot.
It converts the resulting delay to a terminal span using
phase-4 CPU rounding. The host check requires the observed
terminal span to match at least one independently admitted
slot for each visit. It reports when the edge admits more
than one result. The separate drain span remains diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dirty-stream-clock.z64 2467 1b
python3 -B tools/check_dsr1_stream_clock.py mailbox.bin --check
```

[Original-console qualification](qualification/memory.md#dsr1-independent-bank-clock-for-repeated-dirty-writes)

## Other tests affected by refresh

| Tests | Possible refresh contribution | Contract |
| --- | --- | --- |
| SP DMA, including progressive transfers and IMEM arrival/fetch races | RDRAM transfer progress and completion | Keep automatic refresh; DMA is part of the interaction under test. Functional cursor/data checks do not imply a fixed bandwidth. |
| CPU/RSP concurrent loops (298–299) | DMA progressing alongside a resident CPU loop | Keep automatic refresh and retain the DMA progress witnesses. |
| RDP memory operations, including newer main's fill-cost 386 | Command fetch, framebuffer/depth writes, texture reads | Keep automatic refresh for functional and contention tests. Completion timing can include refresh. |
| VI and paced RDP/VI (including 378–379) | Framebuffer reads share RDRAM; refresh scheduling follows HSYNC | Keep the specified VI geometry and normal refresh. Visible-versus-blank comparisons do not isolate VI from refresh phase. |
| AI, PI, SI DMA | Their RDRAM side and CPU completion polling | Keep automatic refresh for end-to-end device tests. Peripheral or launcher failures still need separate investigation. |
| RSP scalar branches (1025, newer main) | CPU observation of completion; the scored RSP program itself has no RDRAM traffic | No range change supported by the matched control below. |

Disabling refresh around every memory-related test would change the
interaction being measured. Conversely, a fixed latency reference for a
new isolated RDP or DMA baseline should control refresh explicitly before
calibration. An empty VI horizontal window preserves HSYNC and refresh;
it does not disable refresh. The guard's accelerated HSYNC is unsuitable
for tests that require ordinary active scanout.

### Quiet uncached RAM to RI register turns

Cold on-demand #4002 compares the #1206 eight-load uncached ring and
ninth register access in a short quiet window. It uses the legacy
64-node, 16-byte-stride ring at physical `0x276000`, H_SYNC 1023 and
matching LEAP. The fixture crosses an empty VI field and stops
scanout. Automatic refresh stays enabled throughout the sweep.

Selector 0 runs the stock cadence with RI_REFRESH. Selectors 1 and 2
run the full matrix in opposite orders and exchange the two reference
BANK polarities. Every visit uses the in-fixture DPC origin to select
one of six actual CPU phases at +160 or +288 Count from the last
BANK bracket midpoint. The immediate post-close RI read verifies
the same BANK state before the next possible refresh opportunity.
Both original transition reads on either side are retained.

The RI LW has the same PC at `0x801a6400` for RI_REFRESH, RI_SELECT,
and the resident source. The stock schedule uses an adjacent
dependent SRL and the seven legacy slots through the branch delay.
The longer schedules move three independent slots between the
pre-load, load-use and post-use positions. Separate launches stop
before the register load, just after it, after its consumer, or at
the end of one, two, and four complete iterations. The ROM checks
the returned word and consumer, ring pointer and contents, BANK
witnesses, resident tags, and exact per-phase elapsed CPU clocks.
[VR4300 User's Manual §4.6.5](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=110) ·
[§6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rut1.z64 4002 1
python3 -B tools/check_ri_register_turn.py mailbox.bin --check
```

### One refresh opportunity in the uncached ring

Cold #1211 selectors `1` and `2` sweep RWR1 in reciprocal
orders on NTSC consoles with an Expansion Pak. They use the
legacy 64-pointer ring at physical `0x276000`, with one
pointer at the start of each 16-byte
line. The one-, two-, three-, and eight-word prefixes use the
same first LW and dependent address register. The pair has
variants with one, three, and six independent instruction
slots after its first LW. The two- and eight-word prefixes
also have arms with an RI_REFRESH read or a resident cached
sham after the last word and its dependent consumer.

The fixture inherits stopped NTSC video with H_SYNC 2047 and
V_SYNC 0, and primes a word in the same RDRAM page. Every
launch uses the guarded DPC origin and retains the realized CP0
Count half. The sweeps exercise both halves. The code warms the
installed sampler before clearing the eight congruent D-cache
indices. It records their tag
states before and after the chain. The packet stores the final
ring pointer, observer's returned word, raw Count triplets,
previous BANK brackets, and two later BANK confirmations.
The pure chain executes only the warmed loads and register
instructions between the opening and closing taps.
[VR4300 User's Manual §§4.6.5, 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

Separate RRA1 register-marker visits determine the feasible
rate and epoch. Every fifth planned marker is withheld during
the training fit. The decoder also checks the final raw BANK
bracket from each visit against the sparse polling reference.
The nominal period schedules the local opening and labels
opportunities. The marker bounds project the active aperture.
The ROM scores exact quiet spans at all six DPC phases and
checks the pure chain's crossing spans at phases 1 and 4
against the physically admissible RCP slots. The RI observer
comparisons and unresolved BANK transitions remain diagnostic.

Successive quiet words on the legacy page admit requests
22 RCP slots apart. Before an affected word, the previous
word holds refresh through slot 12 from its admission. The
next request's delay is the 54-slot refresh service plus
the later of the edge and that release, minus the next
request's nominal issue. In the last word the terminal
span rounds the delay to CPU clocks. An immediately
dependent successor rounds the delay up to a pair of RCP
slots. The eight-word control uses the same law as the pair,
with a single refresh delay propagated through the suffix.

Selectors `3` and `4` compare the legacy first word with
physical `0x1b2800` and `0x1b2a00` in the same warmed
sampler. Those two lower addresses have a 54-slot falling
hold and a 56-slot rising hold, including the two primer
offsets tested at `0x1b2a00`. The legacy ring has a
54-slot hold under either BANK direction. These selectors
also sweep the last eligible slot of the pure pair and
eight-word prefix. Both BANK directions measured an 81-CPU-clock
delay at slots 22 and 154 respectively, followed by the exact
quiet cost at slots 23 and 155.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rwr1.z64 1211 0x01
python3 -B tools/check_refresh_word_handoff.py mailbox.bin --check --json rwr1.json
```

### Test 1025 control

The 1025 RSP program and CPU polling implementation from source
`fcdf2543151dabfcc8a7c89b902293ab1dcd7f35` were copied unchanged into a
diagnostic build. Eight passes alternated native HSYNC/LEAP and accelerated
`1023` / `03ff03ff`, with an empty horizontal window in both arms.
All 384 trials passed, including the final DMEM checksum, HALT/BROKE, PC,
and absence of DMA.

Across all arms, native tight-poll completion bounds covered
18429–18489 Count for untaken branches and 19959–19996 for taken branches;
accelerated bounds covered 18420–18489 and 19956–20007. Tight brackets were
at most 34 Count in either mode. Sparse polling produced brackets up to
118 Count in either mode. The distributions overlap and give no evidence
that refresh changes the RSP's branch issue cost or requires wider bounds.
The diagnostic ROM SHA-256 was
`c72390c70eca2d51eb3e2fe751fb5fdf7453e713b31afb0add21fcf72fd0bf35`.
This is a refresh-rate control, not an electrical timestamp of RSP halt.
Changing refresh rate can still alter CPU observation phase.

## Explicit refresh contention

Current IDs are 1200–1229. Pre-integration archived refresh runs used
1100–1129; those receipts keep their original IDs, and the decoder supports
both namespaces. Current ROMs use the earlier IDs for separate RDP tests.

IDs 1200–1229 compare enabled and disabled automatic refresh with VI output
off. Both arms use the same accelerated HSYNC/LEAP and recovery sweeps.
The enabled arm never rewrites an already-enabled RI register. Each pair
starts from an observed refresh-bank transition, with Count bounds retained
for that observation. An individual run uses sixteen phase offsets and both
visit orders. Default uses offsets 0, 2, 8, 11, 12 and 15 for CPU loads
and the device-specific offsets below. Each selected offset runs in
both orders. The SP write and RDP fill cohorts complete and verify an
enabled priming write before sampling the paired timings.

| IDs | Workload |
| --- | --- |
| 1200–1205 | Resident cached dependent loads with an RI observer and a cached control |
| 1206–1211 | Uncached dependent loads with one controlled refresh per enabled block |
| 1212–1217 | SP DMA from RDRAM to DMEM |
| 1218–1223 | SP DMA from DMEM to RDRAM |
| 1224–1229 | RDP RGBA16 framebuffer fill and FullSync |

### RHC1 resident ring and RI observer

The original #1200–1205 cohort and Count bounds cover 256 turns of
eight dependent cached LWs followed by an RI_REFRESH read. A second
observer reads the first warm ring word at the same LW PC. The
copied sampler warms all 64 ring lines and its instruction image.
From the opening Count stamp through the closing stamp it accesses
only the ring, the selected observer address, and CP0 Count. The
post-body RI read and trace stores occur after the close.

Default retains the legacy pairs and includes one cached control
pair at each of the six DPC-relative phases. The two arms both take
`25 × turns + 8` CPU clocks. The eight dependent ring LWs have seven
load-use stalls. The cached observer has one stall before its SRL.
The remaining instructions and the fixed bookends account for the
rest of the measured interval. [VR4300 User's Manual §4.6.5](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=110)

Select #1205 parameter `0` for the legacy full cohort. Parameters
`1` and `2` cross the two observers and refresh states in opposite
orders. They retain prefixes around the first expected BANK
transition and the full 256 turns. The independent DPC origin is
sampled before warming. Two Count reads three clocks apart recover
the half at each end. The packet records the pre-window BANK bracket,
in-loop RI values and transition count for the RI arm, the post-body RI
bracket, and the cohort's VI register state. [VR4300 User's Manual §6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rhc1.z64 1205 1
python3 -B tools/check_refresh_hot.py mailbox.bin --check --json rhc1.json
```

The standard #1205 failure export includes the RHC1 packet. The host
decoder reports phase-matched pairs, preserves the separate age
brackets, and identifies skipped *expected* opportunities when the
opening and post-body bracket leave only one intervening opportunity.
[Original-console qualification](qualification/timing-state.md#rhc1-resident-ring-and-ri-observer)

### Controlled refresh collisions in the uncached ring

#1210 and #1211 score the minimum and maximum paired slowdown of
2,048 dependent KSEG1 loads on the [64-node ring](#one-refresh-opportunity-in-the-uncached-ring).
The comparison sums 40 separately synchronized blocks. It excludes the
waits, primers and RI reads between blocks. The first 32 blocks each
follow 48 pointers and the last eight follow 64. Both arms start each
block at physical `0x276000` and check the terminal pointer. Parameters
1–4 of #1211 run the separate word-handoff scopes.

The installed loop at `0x80286000` warms its instruction lines and
the 40 × 96-byte trace at `0x80277000`. From the first tap through
the last tap of a block, only the uncached ring and the resident
trace are accessed. Every eight loads, a dependent OR completes the
last word and two Count reads three clocks apart identify the CPU
half. On NTSC with 8 MiB, the ROM checks **every** tap-to-tap interval
in CPU clocks. Only the final sum is converted to Count for the six
result rows.

Both arms park VI with H_SYNC and both LEAP halves set to 1535 on
NTSC. The nominal line is 2,958 CPU clocks. The shared guard acquires
a rising BANK edge and handles the pause, resume and recovery sweeps.

* **Paused.** Issue the first primer ten lines plus 60 Count after
  the guard's upper timestamp. Advance each subsequent gate by 1,479
  Count from its scheduled time. This keeps the loads away from
  horizontal edges even with automatic refresh off. At ±500 ppm the
  drift through the 49th line is under 74 CPU clocks. The 120-clock
  offset and the space after the longest block absorb that drift.
* **Enabled.** A bounded BANK poll locates a transition after warming.
  Issue a dependent read of the last ring node during the following
  burst. It returns the first pointer when RAM becomes available.
  Use that release as the time reference for the next collision.
  Schedule the next primer two lines less 42 Count from this return.
  Each block therefore projects just one line to the measured event,
  with less than 1.5 clocks of drift at ±500 ppm. A quiet primer
  takes 17–18 Count. The setup check requires more than 24 and at
  most 64 Count to distinguish a held primer and bound its return.
  The two outer RI reads must see a BANK change and the opening
  must be at phase zero modulo three from the DPC origin. The
  paused arm checks the same opening phase and stable BANK.

A quiet turn takes `8 × 33 + 9 = 273` CPU clocks. The seventh turn
of each long block includes three more clocks for the length decision.
A refresh arriving while the preceding word still holds RAM starts
at slot 12 from its admission. Service takes 54 RCP slots and the next
word would have been admitted at slot 22. This leaves
`(12 + 54 − 22) × 3/2 = 66` extra CPU clocks. Across a tap the nine
clocks of spacing absorb part of the hold, leaving **57**.

For phase `p`, let `q = p / 4` using integer division and `m = p % 4`.
The launch delay moves the edge earlier in the chain by 273 clocks
per increment of `q`. The other offsets move by a word or across a
tap. The predictions below use one-based word and turn numbers.

| Placement | Edge after word | Turn charged | Extra CPU clocks |
| --- | ---: | ---: | ---: |
| m = 0, short block | 41 − 8q | 6 − q | 66 |
| m = 0, long block | 40 − 8q | 6 − q | 57 |
| m = 1, 2 or 3 | 40 − m − 8q | 5 − q | 66 |

All other turns must take their quiet cost. Each disabled visit
sums to 34,956 Count. Mode zero adds `(32 × 66 + 8 × 57) / 2 = 1,284`
Count and the other modes add `40 × 66 / 2 = 1,320` Count. Both
orders must satisfy the same predictions. A correct extremum cannot
compensate for a misplaced hold.

In the `REFRESH` record, `start` is the first block opening and
`edges` counts blocks with different BANK endpoints. The enabled and
disabled start ages intentionally differ. On a checkpoint failure
`REFRESH_RING` reports the emitting ID, cohort, sample, zero-based
block, one-based turn (zero for setup), observed and expected values,
primer issue and return Count, both RI words and terminal pointer.
[Original-console controls](qualification/timing-state.md#uncached-ring-refresh-collisions)

### Refresh contention grades

Each group reports disabled minimum/maximum, enabled minimum/maximum, and
minimum/maximum paired enabled-minus-disabled differences, all in Count.
Differences are signed. On NTSC with 8 MiB, the ROM scores the paired
minimum and maximum. The uncached ring uses the exact predictions
above. The cached ring retains separate bounds for the two extrema.
The SP DMA and RDP fill grades bracket each paired difference from
the last busy and first complete polls in both arms. Every pair must resolve
a positive cost. The grade uses the feasible value nearest the center of
the calibrated band for each extremum. The retained timestamps give
the raw poll endpoints. Enabled CPU trials must witness BANK transitions.
Device trials retain the before/after BANK parity. An even number of
transitions leaves the endpoints equal. The bank edge before launch
separately verifies that refresh runs.
For SP DMA and RDP fill both visits use a rising BANK edge and a launch gate at
`1024 + 64 × phase` Count after its upper timestamp. The ROM checks that
the launch-age brackets overlap. The scratch sampler reads RI shortly
before the gate, then waits for the tail of the transfer before polling
SP_STATUS or the MI DP interrupt. It timestamps the last busy and first
complete samples without another RI read. Default retains read phases 0 and 5 and write phases 0
and 13. RDP fill uses phases 2 and 8. Phase 2 stays within the short-cost regime
when the refresh edge falls anywhere in its observed polling bracket. These phases cover the short
and long refresh costs from the full sweep.
On the calibration console, each SP completion bracket was 26–28 Count
wide, and the full-sweep maximum difference was bracketed by 307–361
Count for reads and 310–365 Count for writes across two sweeps.
The read minimum brackets from the full sweeps and the cold and warm
compact cohorts span 247–309 Count. The 235–320 Count band grades this
matched-phase minimum with the completion bracket. The old first-poll
minimum was sensitive to where the transfer completed between status reads.

For RDP fill, three matched sweeps measured a 16-Count bracket for each
completion. The minimum difference fell within 482–515 Count and the
maximum within 538–570 Count. The 475–525 and 525–575 Count bands grade
these extrema. The prior sampler added a RI read and the wait to the first
completed poll to the elapsed time. It could shift the measured difference
by a polling interval as either arm crossed that poll.

Data and device completion checks must pass before any
cohort is accepted; a failed witness produces an exact failure.

The cached ring includes matched RI polling in both arms. Device probes
read RI only before launch and after completion. Pilot probes that also
polled RI during SP/RDP work lost payload blocks or failed to complete,
even with refresh enabled; removing those reads restored their data and
completion checks. Their failure logs are retained as diagnostic evidence.
A matched control added only one RI read to the working polling kernel
(ROM `cf577688c549c0ab72680b3d22d4fa47204898ae1b1f05c8657dede29611d208`)
and reproduced all three device failures. This establishes an unsafe probe
interaction on the tested console, without identifying its electrical cause.
The passing probes poll only device completion while the device is active.
Device timings
include launch and polling; their raw lower/upper stamps bracket CPU-observed
completion. They are instrumented workload costs, not isolated RDRAM bus
latencies. The accelerated schedule deliberately increases refresh pressure;
these differences are not predictions for a native PAL or NTSC workload.

Use `python3 -B tools/check_refresh.py console.txt --apertures` to
inspect the actual CPU start apertures alongside the existing grades. A
start stamp has age `[(start - edge_hi) mod 2^32, (start - edge_lo) mod 2^32]`
relative to the preparation edge. The uncached ring aligns each block
independently. For device workloads the stamp precedes the RI read
and device write. In the refresh-disabled arm this is elapsed time
since preparation. Match actual apertures, visit order and starting
BANK as well as the requested phase. An intersection only establishes
a possible match. Ending BANK parity reports whether the two observed
endpoints differ.

The archived #1212 phase-8 data show why this matters. Across six
cohorts, the OFF→ON order had disjoint CPU start apertures in all six
and the ON→OFF order overlapped in all six. The enabled upper
completion bound stayed within 8012–8016 Count, while the disabled bound
moved from 7695–7712 to 7606–7616. The signed upper-bound contrast
therefore moved from +304…+317 to +396…+410 Count. The completion
brackets overlapped. Interpret this as order-dependent baseline
variation. For attribution, match cache and victim state and consider
a reciprocal OFF/OFF sham with the sampler prewarmed before each visit.
Record the final RDRAM producer after preparation. A dirty CPU cache
line and a modified RDRAM row are separate states.

### REF_ROW cursor diagnostics

`python3 -B tools/check_refresh.py console.txt --ri-rows` summarizes
the raw #1231 `RIROWS` records, omitting unchanged transcript reprints.
It brackets the addressed REF_ROW value with the two RI_REFRESH BANK
samples and compares successive stable records within the same arm and
phase. On the qualified version-1 NEC topology the row is
`(word >> 25) | ((word >> 1) & 0x180)` and the sampled bank is bit 19.
The archived ten batches had 3236 stable samples agreeing with RI BANK
and 124 straddled samples. The reported adjacent enabled observations
had 513 rising steps with the same row, 521 falling steps advancing
by four modulo 512, and 1126 same-bank pairs retaining the row. All 1080
gated pairs retained the row. Limit the single-transition interpretation
to the measured aperture and active H_SYNC. The #1231 zero-V_SYNC
control exercises cursor progress while the vertical beam is stationary.

The four-row step implies 256 alternating transitions per cursor circuit
on that topology. Keep the existing 512-transition recovery sweep and
two-microsecond settling wait. Cursor progression alone cannot verify
when every cell has completed restoration. Keep the write-on-change
policy, the timeout and fault recovery, and the restriction on extra RI
reads during DMA. The device's documented minimum retry intervals are
22/30 Rambus clocks on clean/dirty conflicts and 213/221 on burst
refresh. They describe device timing. [NEC µPD488170L, §§8.2.1–2 and p. 46](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

## Read-only RI bank status

The stopped-scanout control in Default test #1595 reads physical
`0x0470001c` with automatic refresh enabled and H_SYNC pinned. The primary
sampler warms its fixed I-cache lines at `0x801a6000`, primes
`0x0d7000` or `0x1d7000`, then selects a same-address access or
an address with the `0x800`, `0x100000`, or `0x100800` bits
toggled. The same operation PC executes an uncached load, a
same-value uncached store, or a register-only sham. Two different
source words and reciprocal visit order distinguish the status
signal from stale bus data. All arms use the same barriers. The
status before and after the operation and after rereading the
primed address travels with the raw Count brackets and memory
guards. Trace writes follow those observations.

The known 8 MiB NEC profile is identified by TYPE `0xB4190010`,
manufacturer `0x500`, device ID zero and AddressSelect zero.
The ROM scores a store-set bit of `0x100` or `0x200` in each
address placement on that profile. It also checks that the load
and sham visits do not set either bit. Other topologies retain the
data, timing-integrity and layout checks. No arm writes BANK_STATUS
or RI_REFRESH.

Separate register-only timing visits start after an observed BANK
flip into each phase. After matched loads and stores they sample
status and reread at a short unchanged-BANK cut or after one or two
observed flips. The packet retains the raw RI words, brackets and
phase mismatch or timeout. These diagnostics leave timing and
the exact refresh count open. Figure 37H of the controller patent
and the device retry tables motivate the comparison. The device
Row register itself is outside this measurement. [US 6,239,810 B1,
Figures 37F–H](https://patentimages.storage.googleapis.com/46/94/02/b2012efd9f1ba8/US6239810.pdf#page=53)

`RUN 1595` and `RAW 1595` retrieve the RBS1 packet.
`python3 -B tools/check_ri_bank_status.py bank-status.bin --rows`
shows the raw words, branch-independent Count cuts, and raw edge
visits. The host totals and signed reread spans are informational.

### Progressive BANK restore

On NTSC with 8 MiB installed, #1595 follows the stopped controls with
16 short progressive visits. They cross both target bank parities,
both starting BANK values and one or two subsequent observed BANK
transitions. H_START is zero and H_SYNC is 3093 throughout. The V
window is empty or passing. VI_ORIGIN is `0x601dc0`, on a different
device from the two target rows. The fixture crosses an empty field
before opening each vertical window and observes VI_CURRENT directly
before and after the timed window.

The copied, warmed worker brackets the transition into the selected
starting BANK phase. It scrubs a different page in the selected bank,
primes the target row and issues an unchanged store 384 Count after the
upper starting-edge stamp. From the timed offer through the terminal
observations the worker keeps its samples in registers. The last old
RI read and first new RI read bracket each transition. The trace also
keeps the largest aperture across consecutive polls. A horizontal
line without a BANK transition does not consume a cut.

The ROM scores the parity-dependent status bit on the qualified NEC
configuration. A rising BANK clears the even bit and a falling BANK
clears the odd bit by the first post-transition status read. Two
observed transitions clear either bit. The physical checks still cover
the data, geometry and aperture sequence on other 8 MiB topologies.
The device's burst-refresh description predicts restoration of the
currently sensed row. The sampler reads the controller's public status
and compares separate successor reads at matched BANK apertures.
[NEC µPD488170L, sections 8.2.1–8.2.2](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

USB `RUN 1595 00000001` adds paired same-value-store and sham visits
with a different-page read at zero, one and two observed transitions.
Separate visits read back the primed page after one and two transitions.
The reads use the same instruction address and a fixed Count delay from
the cut. On the qualified NEC profile the ROM checks 16–21 Count for a
primed-page read, 21–27 Count for a different-page read, and a 1–9 Count
contrast with overlapping opening apertures. The decoder also reports
the separate same-value-store minus sham contrasts for different-page
reads. The RBS1 packet's RBP1 trailer retains the complete observations.

### CPU/SP handoff

The RBS2 companion (#2427) keeps automatic refresh enabled and stops
scanout after an empty vertical field. It runs a cached sampler at
`0x801a6000` with DP idle and the RSP halted. On NTSC with an
Expansion Pak, it uses owned regions at `0x235080` and `0x435080`
with second addresses at +0, +0x800 or +0x100000. The first access
primes then stores one unchanged word from the CPU or writes one
unchanged eight-byte row through SP DMA. The second access is an SP
read or a CPU uncached read. Read-only and parked-SP controls use
the same access slots, Count gates and barriers. An active DMA
completion loop reads only SP_BUSY. [SGI RSP Programmer’s Guide,
DMA Wait and DMA Addressing Bits](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)

The sampler retains the last old and first new BANK read, and raw
BANK_STATUS before, between and after the requests, with Count and
RI_REFRESH at each cut. It opens the requests at +512 and +1088
Count relative to the observed BANK edge. The status observations
and the whole handoff fit within one unchanged-BANK aperture.
Separate visitors start with either bank half of each device and
observe the first subsequent BANK flip after a CPU or SP store.
They carry their own edge bracket and sample the status again after
settling. The device manual distinguishes dirty row replacement
from the restoration performed during refresh. [NEC µPD488170L,
sections 8.2.1 and 8.2.2](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

Test code only reads RI registers. It reports the device identity,
raw timing, observed edges, CPU result, settled SP cursors and data
guards. Verification reads and trace stores follow the sampled window.
The guest grades the dirty-bit transitions on the qualified NEC
profile. Each refresh visit records the largest aperture between
BANK polls through the transition. The guest checks that aperture
before grading the status at the new BANK value. A horizontal line
can pass without a BANK change. The packet retains the elapsed
time to the change alongside the polling aperture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rbs2.z64 2427
python3 -B tools/check_ri_bank_sp_handoff.py cold-a/mailbox.bin --check --rows
```

USB `ACCU64/1 REFRESH` records retain the group ID, cohort, sample index,
phase, refresh enable state, edge bounds, start Count, elapsed completion
bounds, bank-transition count (CPU) or parity (devices), RI before/after values and final
pointer/cursor. Full batches share a cohort across its six metrics;
explicitly rerunning a metric collects a fresh cohort.

Validate retained USB receipts and reconstruct the extrema with
`python3 tools/check_refresh.py console.txt`. It verifies every complete
cohort's ordering and witnesses, and compares all six displayed metrics
after a full sweep. A targeted rerun replaces only its selected displayed
row; the other five keep their older measurements.

The final full warm batch also reproduced the pre-existing VI-history
failure: visible rows 854/856 behaved like blanking, despite their programmed
register state. The same pattern occurred in the unchanged pre-refresh
control. These are retained unqualified fixture measurements, excluded
explicitly from valid visible-mode calibration. The new refresh cohorts
and all 83 cache/refill baseline timings passed in that batch.

## Programmed RI refresh delays

On-demand #2409 (`ri.refresh-programmed-delay`, packet RFD1) uses
an NTSC horizontal total of 3093 with an empty horizontal window,
stopped pixel fetch and automatic refresh continuously enabled. The
probe saves the inherited controller state, including RI_ERROR. Its
programmed arms compare a same-value RI_REFRESH store with a +8
increment of either the dirty or the clean byte. It holds
MultiBank, optimization, enable and the operating mode constant.
Write and restore readback comparisons mask the moving BANK bit.
The test first checks each setting in a parked, no-demand visitor.
`RUN 2409 00000001` selects the no-write stock comparison.

The warmed instruction image at `0x801ea000` offers the RI store at a
fixed Count age from a falling BANK observation. It brackets the write
and the next rising edge, then measures a rising-to-falling interval
under the selected setting. A later rising edge and that interval
project the following falling edge. The CPU opens its LW at a few
signed offsets from the projection. Separately repeated no-demand
visitors continue to the first observed falling edge, providing a
measured bracket for the projection error. Raw phase fields distinguish
this witness from an individually observed crossing.

The precursor primes physical `0x501080` with an uncached read. The
committed-store arm writes the same word back and executes SYNC.
The fixture retains BANK_STATUS around this preparation. The CPU
demand uses `0x501080`, `0x401080` or `0x335080`. On the known
NEC topology the first two are opposite bank halves of selector 2,
and the last is on selector 1. The scope reads their type, device ID,
AddressSelect and maker without changing the device settings. The
independent [manual-current routing comparison](memory-map.md#reciprocal-manual-current-routing)
established the selector placements.

The separate live-SP arms launch one resident 320-byte RSP read
from disjoint physical `0x622840`. Their paired parked visits use
the same CPU launch slot. The guest retains the HALT release,
demand open and return, and the RSP BREAK interrupt bracket via
Cause.IP2. No RI register is polled between release and BREAK.
The packet includes the independent SP payload, cursor, pending
and ACK checks. The sampler logs after the demand and restores
the original RI refresh policy before returning. The guarded
fault path restores refresh policy and the claimed devices.

The RI byte settings are observed independently from the request
latency and overlap. For the controller fields and device refresh
minima see [US6239810B1, Fig. 37F](https://patents.google.com/patent/US6239810B1/en)
and [NEC µPD488170L, §§8.2.1–2 and p. 46](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0).

Send `RAW 2409` after either run. The decoder reports signed CPU
spans, projected apertures, and overlapping witness intervals.
The signed programmed-minus-sham and live-minus-parked rows retain
both the projected opening and the write-to-observed-edge intervals.
An interval match identifies a possible phase match across independent
visits. The guest checks functional and restoration witnesses. It exports
the signed timing for analysis.

```sh
python3 tools/check_ri_refresh_delay.py --check report.bin
```

[Original-console qualification](qualification/contention.md#programmed-ri-refresh-delays)

## Long refresh-bank progress scope

Default row #1525 runs this NTSC check. Use `RUN 1525` and `RAW 1525`
to capture its RIP1 packet. `RUN 1230 00000001` and `RAW 1230`
also select it. To measure RI.BANK progress at H_SYNC 1023, the
fixture crosses an empty VI field and
parks the beam before each visit. It keeps automatic refresh enabled.
Both observers launch at the same Count target after parking. The
packet retains the realized park and line apertures for each pair.

The bracketed observer uses the #1230 Count/RI/Count read order and
per-poll bookkeeping. The post-only observer uses the #799 RI/Count
read order. Both add the same three stores per observed transition.
Their 32-edge and 512-edge visits run forward and in reverse order.
The report retains every observed edge and exports the first and
last 32, every 32nd checkpoint, and the number of observed edges by
the #799 deadline of 656,250 Count. A 200 µs no-edge watchdog and a
24 ms total bound preserve partial progress and the stop reason.

The scope verifies the matched launch, alternating bank samples,
and at least one resolved multi-line gap in each of the first
and last quarters of a 512-edge visit. The 32-edge excerpts
remain available for comparing poll phase. In the 512-edge visits it
checks that the post-only observer reaches the target by the #799
deadline and that the bracketed observer reaches it after that
deadline. The addressed REF_ROW measurement is a separate #1231
scope. Read the RIP1 packet with:

```sh
python3 -B tools/check_refresh_progress.py progress.bin
```

Add `--all-edges` for all raw Count brackets and RI words. Decoded gap
lengths describe successive observed bank values. Inferring refresh
work or counting missed toggles requires an independent witness.

### Per-poll observer slots

Send `RUN 1230 00000004` followed by `RAW 1230` for two reciprocal
visits to five 512-edge observers. The scope keeps the bracketed and
post-only bodies, then reuses the bracketed body with the following
instruction-slot controls.

- Replace the two ordinary per-poll stores with NOPs.
- Replace the leading Count read and subtract with register-only
  slots. The lower edge bracket then comes from the trailing Count
  two polls back, as in the post-only observer.
- Apply both replacements.

The patched arms keep the bracketed body's RI read, trailing Count
and subtract, branch positions, and three stores per observed
transition. The work and code addresses and the launch
target of +768 Count after VI park are fixed. The packet retains
both actual launch brackets, initial RI words, edge progress and
timeout status. The original short and long controls remain at
`RUN 1230 00000001`.

The ROM checks launch, trace integrity and completion in each
arm. The original observers also retain their horizon and
early/late gap checks.

```sh
python3 -B tools/check_refresh_progress.py observer-slots.bin --all-edges
```

The decoder reports each variant's signed deadline edge count,
time to edge 512 and third edge relative to its first. It records
whether the park-relative and line-two-relative launch brackets
intersect and whether the initial RI words agree.
[Console qualification](qualification/timing-state.md#per-poll-observer-slots)

## BANK phase across VI blanking and re-enable

ID 2493 (RVB1) measures automatic refresh and VI_CURRENT on NTSC
with H_START and the vertical display window closed. The active
control is `0x13016`. V_SYNC is 525 and H_SYNC is 3093 with both
LEAP halves set to 3093. The fixture first crosses an empty
field. It keeps SP, DP, AI, PI and SI idle and changes only
VI_CONTROL during a visit.

A scratch-resident sampler uses the observed VI_CURRENT 190→192
transition. A CP0 Count gate schedules the blank store at +360, +1460,
or +2560 Count from the closing read at line 192. All three arms
write `0`, then restore `0x13016` at the same later Count gate.
The unchanged arm writes `0x13016` at both gates. It uses the
same polling and store sequence. Each event includes an opening
and closing Count bracketing the VI_CURRENT, BANK or control
observation. The stores have explicit completion barriers. Both
control readbacks and initial BANK are retained. The polling
path keeps previous observations and gates in CPU registers and
uses uncached trace stores only on events. Each transition
bracket accounts for the time spent writing the preceding event.

The ROM checks the control and refreshed state and requires
consecutive BANK brackets to admit the ordinary line period
through blanking and through both unchanged stores. Following
a real re-enable, the first BANK bracket must intersect the interval
from the store through 128 Count after it. The following observed
intervals must return to the ordinary period.
The check uses the enclosing brackets and makes no assumption
about which BANK polarity starts a visit. See the [RCP Video
Interface register descriptions](https://shygoo.net/o64-backup/attachments/Reality%20Coprocessor.pdf#page=4)
and [VR4300 Count](https://hack64.net/docs/VR43XX.pdf#page=164).

`RUN 2493` runs the four representative visits. `RUN 2493 00000001`
visits the same anchor on later fields in reverse order, moves the
re-enable gate independently, and adds matched controls around
field rollover. The last pair uses a LEAP duration 128 units
longer than H_SYNC, as in [#1572's progressive LEAP probe](cpu.md#vlp1-progressive-field-and-leap-timing).
The long-LEAP phase shift remains observational. The ROM still
checks that those visits capture both stores, their readbacks,
the starting geometry and BANK progression.

Send `RAW 2493` after either command or use a selected cold scope.
The decoder projects an ordinary Count train from the BANK
brackets preceding blanking. Its signed residuals compare each
observed edge to its ordinal position in that train. The raw
VI, BANK and store brackets remain in the decoded JSON.

```sh
python3 tools/scope_mailbox.py select accu64.z64 bank-vi-scope.z64 2493 00000001
python3 tools/check_ri_vi_blank.py raw.bin --json bank-vi.json
```

[Original-console and emulator results](qualification/timing-state.md#rvb1-bank-phase-across-vi-blanking)

### BANK observation under steady progressive scanout

RVS1 (#4170) compares the same warmed RI read slot under two versions of
the NTSC progressive raster. H_START stays closed and VI_ORIGIN stays at
`0x601dc0`, in Expansion Pak RAM away from the RBP1 BANK test device.
VI_CONTROL, H_SYNC 3093, V_SYNC 525 and equal LEAP are held throughout the
comparison. The two arms set V_START to an empty window and to the RBP1
passing window. Each crosses a field boundary before taking central
measurements.

Both windows use the same central VI compare line schedule. The sampler
confirms the preceding VI_CURRENT value, brackets the masked Cause.IP2
edge and projects four or five line periods to the target. The guarded
DPC origin and adjacent Count reads identify the CPU/RCP issue phase
and dependent reply. A fixed NOP runway steps the realized opening by
one CPU clock. Three preceding and two following BANK brackets constrain
the cadence. Distant early, late and midpoint reads establish the
expected direction and the stable state of the target line.

The first opcode slot contains a register sham, RI_REFRESH read or
independent KSEG1 demand. The second slot can read RI_REFRESH one
polling iteration later, or make the matched RAM demand after a sham
or RI read. Both slots have their own issue, dependent reply and
payload witnesses. An omitted BANK toggle requires a slow old-bit RI
reply at the target aperture. The late read and midpoint must agree
where both see the settled state. The next two toggles retain their
original line ordinals. The RAM demand measures the memory service
window independently of the RI reply.

Default samples both windows and BANK directions, including quiet
flanks and a central service-window demand. Parameter 1 reverses the
compact visit order. Parameters 2–5 expand the empty window in both
BANK directions and visit orders. Parameters 6–9 do the same for the
passing window. The expanded scopes sweep −64 through +64 CPU clocks
and keep the wider −128 and +144 controls.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
[RCP Video Interface registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L476)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vertical-strobe.z64 4170 6
python3 -B tools/check_ri_vertical_strobe.py mailbox.bin --rows
```

### Isolated BANK observer

ID 4007 (RBO1) uses the same running empty raster as RVB1. A
VI_CURRENT transition anchors the 3,093/525 geometry independently of
BANK. Three preceding and two following BANK opportunities are sampled
with separate reads on either side of the edge. The target aperture
has its own distant samples and a midpoint confirmation before the
next line. The intervention runs on the uninterrupted warmed sampler.
It records the DPC-relative issue phase and the dependent return
through a matched opcode slot.

The compact and scoped arms compare a register sham, VI alone, RI
alone, VI then RI, and the RI/VI prefix with and without the final
RI_REFRESH read. Two arms add a KSEG1 demand at an independent Count
deadline with the same RI/VI prefix. The sampler records the actual
opening and return of that demand. Stock #2493 provides the repeated
polling control. At restart the sampler times the first opportunity
after a long blank. The following windows follow the actual enable
store, including when preceding loads defer it.

For the running opportunity, a returned old BANK bit with exactly
three additional RI return clocks identifies the suppressed-toggle
case. Both following edges still use their scheduled ordinals.
Every other visit must show the target toggle, including the
restart visits. The ROM fits a single rational period to all
brackets within each epoch. An inhibited visit also has to admit
the projected opportunity within the measured transaction. The
restart has an independent store-relative epoch and shares the
period with the preceding train. The sham, the separated RI reads
and the adjacent restart read have absolute timing checks. RAM
must return at its quiet latency on the separated cuts and when
the running toggle is suppressed. The remaining near-edge RAM
cuts retain their measured timings and actual phase for matched
comparisons.

Parameter 1 reverses the compact order. Parameters 2 and 3 sweep
the running edge, 4 and 5 sweep the first restart edge, and 6 and 7
densely sweep the two running RAM-demand arms. Each pair applies
the same arms in reciprocal order.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
[RCP Video Interface registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L476)
[Scope decoder](../tools/check_ri_bank_observer.py)

### First BANK observer after disabling VI output

RFP1 (#4169) starts with RVB1's NTSC empty raster. Three
preceding BANK brackets project the target opportunity. The
fixture writes either zero or the unchanged VI_CONTROL value
at an early or late Count gate and reads the control back before
the timed shot. A later stopped control confirms the three
intervening opportunities with distant reads. Each mode is
also measured with an eight-pair RI_REFRESH/VI_CURRENT prefix
or its VI/VI counterpart before the store.

The warmed sampler holds the shot and reply timestamps in
registers. It compares an empty shot, one RI or VI read, and
three tightly spaced RI or VI reads. Adjacent Count samples
recover the half-Count at each individual reply. The ROM
validates each duration against the measured DPC-relative
phase. A slow RI read of the old BANK bit requires an omitted
toggle. A slow read of the new bit retains the ordinary toggle.
Distant samples beyond the shot and at the midpoint separate
the stable BANK state from a single readback. The two next
ordinals must still fit the preceding train. A matched
VI_CONTROL readback bounds acceptance of the posted store.

Default visits all five modes and all five shot arms with
both prefixes at the central cut. Scoped pairs 1–4 and 5–8
keep the raster running through the early and late gates.
Pairs 9–12 and 13–16 blank early or late before the first
target. Parameters 17–20 target a later stopped opportunity.
Each group covers the two prefix treatments. Even parameters
reverse the matching odd schedule. The expanded cuts move the
opening by individual CPU clocks from −32 through +32, with
wider cuts at −96 and +96 and both BANK directions.
[Console qualification](qualification/timing-state.md#rfp1-first-bank-observer-after-vi-blanking)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 first-blank.z64 4169 9
python3 -B tools/check_ri_first_blank.py mailbox.bin --check
```

## RI read at a BANK opportunity with a cold refill

ID 2497 (RCS1) uses NTSC H_SYNC 3093 and equal LEAP with automatic
refresh enabled. It crosses an empty VI field before stopping
scanout. The timed code resides at fixed scratch addresses and
the live schedule and readings stay in registers through the
last quiet confirmation. SP, DP, AI, PI and SI stay idle.

Four preceding BANK transition brackets anchor the trial. The
shot gate uses the midpoint of the final bracket plus the
nominal 2,979 Count period and a signed shot offset. At the same
instruction slot the sampler reads RI_REFRESH, RI_SELECT, or a
resident word, or executes a register-only sham. The shot
uses a selected CPU-clock residue and retains both Count
stamps used to verify it.

An independent absolute Count gate issues a single cold load at
the RFH1 physical address `0x1b2a00` in the same opportunity.
The sampler invalidates the clean data line before the anchor
and checks its tag before and after. A paired visit keeps this
slot register-only. The refill opening can slip if the earlier
load has yet to return. Use the actual opening, CPU phase and
latency when comparing visits. The two later RI reads are
scheduled at +192 Count and one nominal period later, after the
timed refill. Three further edge brackets constrain the phase
projection.

The ROM checks the returned words, refill tags, opening phase,
BANK progression, and timing of the far, register-only and
ordinary-cadence refill controls. At a given phase the RFH1
comparison measures visibility of BANK and CPU service separately.
A later BANK sample alone does not date an underlying service
event. The decoder matches visits on target direction, actual
shot and refill CPU phase, and intersecting issue-age brackets.
It retains every BANK outcome, including an unchanged bit, and
reports the matched observations without scoring their frequency.
[VR4300 User's Manual §§4.6.5–7](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.2, data cache](https://hack64.net/docs/VR43XX.pdf#page=281)

`RUN 2497` uses a far control and two near-edge settings in
both directions. Parameters 1 and 2 sweep the shot with refill
gates at nominal +8 and +16 Count. Parameter 3 steps around the
historical −16 Count setting at all six CPU phases. Send
`RAW 2497` to retrieve the complete RCS1 packet.

```sh
python3 tools/scope_mailbox.py select accu64.z64 ri-collision.z64 2497 00000001
python3 tools/check_ri_collision.py raw.bin --json collision.json
```

[Original-console and emulator results](qualification/timing-state.md#rcs1-ri-collision-and-independent-refill)

### Same-address CPU reads at a BANK opportunity

Parameters `0x04` and `0x05` of #2497 run the RCD1 demand
sweep with scanout stopped. Both issue one `LW` to physical word
`0x1b2a00` at the same PC. The KSEG1 word bypasses the D-cache.
The KSEG0 arms start with a clean invalid line or the same clean
line already resident. The dependent branch and Count stamps use
the same instruction slots in all three arms.

The worker anchors to four preceding BANK brackets. It issues an
uncached prime 300 Count before the projected edge and then
uses register-only scheduling for the demand. Parameter `0x04`
primes `0x1b2b00` within the target 2 KiB page. Parameter `0x05`
primes the next page at `0x1b3300`. The sampler keeps the DPC Count
origin from `accu_rdp_entry_phase` and gates reciprocal runs at
opening-stamp phases 0 and 3. The `LW` issues one clock later,
at phase 1 or 4. The sweep includes both BANK polarities and quiet
demand cuts 144 Count before and after the target opportunity.

The demand has paired Count stamps at issue and dependent return.
Quiet RI confirmations and three subsequent BANK brackets follow
the timed work. The decoder intersects the surrounding brackets
after projecting them by the 2,979-Count cadence. It subtracts
each arm's quiet latency at the same phase and BANK direction and
pairs the excess at the same scheduled cut across overlapping
opening brackets with the same confirmation outcome. The projected
BANK aperture dates the visible bit, while admission to the
underlying refresh remains an inference.
[VR4300 User's Manual §§4.6.7, 5.4.3–4 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=112) ·
[§11.3.2, data cache](https://hack64.net/docs/VR43XX.pdf#page=281)

The ROM checks every hot-hit cost and both quiet flanks. At the
separated +20 through +28 Count cuts, it checks the projected
release age and the signed difference between the two arms.
Release age adds the measured issue age to the excess over quiet
latency. The overlapping onset and the taper at the final blocked
cut remain available as raw observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rcd1.z64 2497 4
python3 -B tools/check_ri_collision_demand.py mailbox.bin --json rcd1.json --check
```

[Original-console qualification](qualification/timing-state.md#rcd1-cached-and-uncached-bank-admission)

### Returning word, branch and delay slot

Parameters `0x06` and `0x07` reuse the RCD1 quiet placements with
same-page and displaced-page primes. The prime and complete `LW`
bracket are before the projected BANK opportunity. The sampler
checks the same uncached word, clean refill and resident hit at
physical `0x1b2a00` with scanout stopped. It uses the shared DPC
Count origin and visits each of the three CPU/RCP residues in both
Count halves and both BANK directions. A second pass reverses the
order.

One fixed `LW` precedes a taken BNE or BEQ and its delay-slot OR.
The branch comparison and the OR can independently use the loaded
register or a preloaded register with the same nonzero word. Both
branch opcodes have the same destination beyond the delay slot and
one fall-through instruction. That instruction clears the slot
witness if the branch falls through. The opening triplet clears the
load destination before the `LW` to expose a stale read. Both the
actual load result and the slot witness are retained.

The VR4300 load interlock adds one clock for an immediate consumer.
The ROM scores the entire bracket for each source combination at
its realized phase. The independent branch measures the quiet
return cost before the additional interlock. The slot sees the
word with one instruction already between it and the `LW`.
[VR4300 User's Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§4.6.5, load interlock](https://hack64.net/docs/VR43XX.pdf#page=110)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rcd1-branch.z64 2497 6
python3 -B tools/check_ri_collision_demand.py mailbox.bin --json branch.json --check
```

[Original-console qualification](qualification/timing-state.md#rcd1-quiet-load-return-and-branch-dependencies)

### BANK read cutoff and parked RAM hold

Parameters `0x08` and `0x09` of #2497 run RBH1 in forward and reverse
order. Both treatments cross an empty progressive NTSC field with
closed H_START and identical sync registers. The first stops VI output.
The second runs with color enabled and leaves the vertical window empty.
PI is idle throughout. No DMA offer occurs in this scope.

The RCD1 assembly template uses PGW1's physical guard word `0x1a6308`
and uncached same-page prime `0x1a6200`. Separate visits put RI_REFRESH,
the KSEG1 guard, or the resident alias of the guard at the fixed `LW`.
The prime returns before the register-only phase gate. Both CPU Count
halves use the DPC-calibrated origin. The packet records the prime,
opening and closing Count triplets, BANK brackets and payload and tag
witnesses for both transition directions.
[VR4300 User's Manual §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=110)

The fine sweep measures a first delayed load and a first settled load
against the independently sampled BANK read cutoff. Late BANK probes
constrain the fractional line period. The fit keeps every cadence
consistent with the prior and following BANK brackets and the timed
old and new bit observations. The brackets number refresh opportunities.
Each timed bit is classified using that visit's preceding BANK state.
Subtraction on each fitted clock cancels
the shared epoch before comparing the two VI treatments. The quiet
dependent duration is 37 CPU clocks. Subtract it from the delayed
return to estimate the end of the extra wait. The ROM checks the quiet
and resident controls and the three RAM boundaries relative to the BANK
cutoff. Each boundary must have a bounded aperture and admit an empty-V
minus stopped shift within four CPU clocks of zero.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rbh1.z64 2497 8
python3 -B tools/check_ri_bank_hold.py mailbox.bin --check
```

### Return timing of one register load at a BANK opportunity

#2497 selectors `0x0d` and `0x0e` run the ROS1 register sweep in
opposite orders with H_SYNC and both LEAP halves set to 2047.
Selector `0x0f` uses a smaller 3093 sweep. Each mode crosses an empty
field and stops pixel output with refresh still enabled. The fixture
uses the shared DPC response origin and a warmed variant of the RBH1
sampler at a fixed scratch address.

RI_REFRESH, RI_SELECT, VI_CONTROL, MI_VERSION and the cached RBH1
guard use one `LW` slot. The no-load visit replaces that instruction
with a register move. The Count triplets enclose the slot and its
immediate dependent use. The other instructions in the bracket
operate on registers. Both Count halves are recoverable. The distant control
visits cover all six DPC-relative issue phases and both BANK
directions at the same PC. The near visits step the requested
CPU-clock age one clock at a time and move by at most five clocks
to the programmed issue phase. The packet retains the realized
opening.

Each visit warms the poll through an initial transition before
collecting four previous and three following BANK brackets.
Separate post-shot confirmations retain whether the target
opportunity changed BANK. The decoder fits the refresh cadence
from neighboring brackets and checks separate withheld brackets.
Interleaved marker visits read RI_REFRESH at independently ordered
cuts and constrain the issue-time read cutoff by BANK direction
and CPU/RCP residue. Both reference fits use the independent
observations. The projected age of a cutoff marker
describes the CPU-visible read threshold, which can differ by a
constant bias from the physical refresh event.

The ROM checks exact phase-dependent distant costs for the
registers and exact costs for MI_VERSION, cached LW and the
no-load control throughout the sweep. ROS1 version 4 also scores
the return of RI_REFRESH, RI_SELECT and VI_CONTROL around the
cutoff. Let `p` be the DPC issue phase modulo three. Subtract
`0, −0.5, +0.5` CPU clocks respectively from the measured issue
time. Age is that adjusted time relative to the fitted cutoff
for the numbered opportunity. The quiet cost is `25 + (p == 1)`.

| Adjusted age in CPU clocks | Extra clocks |
| --- | ---: |
| Below −4.5 or at least +4.5 | 0 |
| [−4.5, 0) | 3 |
| [0, 1.5) | `4 + (p == 0)` |
| [1.5, 3) | 3 |
| [3, 4.5) | `1 + (p == 0)` |

The guest considers every interval consistent with the observed
cost. The RI_REFRESH value and independent cutoff markers must use
the old side below zero and the new side from zero onward. In
particular a delayed old RI_REFRESH has exactly three extra clocks.
The fit requires a common period and cutoff epoch for all
observations in the capture. Neighboring read brackets constrain
the period with their own sampling epoch. The period used to label
opportunities supplies no fixed clock ratio to the verdict.
Half-clock integer bounds and rational comparisons retain strict
interval endpoints. Separate feasible pieces are tested for
disjoint latency classes.

Each dense cut has a training visit and a holdout in an independently
permuted order. The ROM first checks feasibility with only the
training visits and independent markers. It then requires a
solution that includes the holdout with the same constraints.
The decoder validates the resulting law with an independent
rational fit and reports a compatible period and cutoff for each
stage. The scoped sweep uses the existing #2497 selection.
[VR4300 manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 ros1.z64 2497 0x0d
python3 -B tools/check_ri_own_strobe.py mailbox.bin --check --json visits.json --table folded.tsv
~~~

### RDRAM admission relative to the register cutoff

#2497 selectors `0x10` and `0x11` run the RRA1 visits in opposite
orders on direct cold NTSC boots. RRA1 checks the inherited stopped
VI state with H_SYNC 2047, V_SYNC 0 and unchanged LEAP. It leaves
refresh enabled, blanks the VI window for the sweep, and checks
restoration after the last visit. Each run spans one continuous
oscillator epoch.

The warmed `ros_ram_sampler` gates its opening against the shared
DPC origin. The ROM verifies the realized phase and retains the
opening, dependent close and post-SYNC Count triplets. The same
copied opcode slot runs an allocating SW, a cold LW, a resident LW,
an uncached RDRAM LW or a separate RI_REFRESH marker. The memory
visits prime a clean row in the same 2 KiB page as the target.
Cross-page controls use the adjacent page with the same prime
sequence. The dependent use precedes the closing stamp and the
post-operation BANK confirmations. Indexed tags, returned values,
backing words before and after store writeback, and adjacent guard
words are checked on the cartridge.

The guest scores the resident LW throughout the sweep, exact distant
controls and a common six-slot RI fit across the two BANK directions.
The quiet latencies in CPU clocks are indexed by DPC phase modulo
three.

| Arm | Phase 0 | Phase 1 | Phase 2 |
| --- | ---: | ---: | ---: |
| Allocating SW | 40 | 41 | 40 |
| Cold LW | 37 | 38 | 37 |
| Resident LW | 4 | 4 | 4 |
| Uncached LW | 36 | 36 | 35 |
| Cross-page SW | 48 | 48 | 47 |
| Cross-page cold LW | 45 | 45 | 44 |
| Cross-page uncached LW | 43 | 44 | 43 |
| RI_REFRESH | 25 | 26 | 25 |

The held-out calibration uses the six-slot time-and-bit rules
above and excludes independently confirmed missing BANK toggles.
Those observations stay in the raw packet.
Ordinals come from local gaps between observed BANK changes. The
nominal 1972-Count period labels those gaps. The fitted period and
read cutoff are free, and the neighboring BANK reads retain their
own epoch. The host projects the held-out markers and each memory
issue over the entire feasible time-and-bit region. Memory issue uses
its measured timestamp directly. The half-clock residue correction
applies to the register marker. The near-memory onset and release
brackets are observational and retain separate BANK directions and
sweep orders.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 admission.z64 2497 0x10
python3 -B tools/check_ros1_ram_admission.py mailbox.bin --check > admission.json
~~~

#### Host grading of individual RAM service slots

The RRA1 and RMB1 host decoders add a per-visit `--check` for the
original RRA1 target `0x801b2a00` and the RMB1 successor at
`0x801a6200`. Both use an independently fitted register cutoff.
The age interval for each visit is projected from the feasible
clock region before grading its RAM cost. RAM durations never
constrain the rate or epoch. The original RRA1 marker and BANK
holdouts retain their own checks. For the per-visit fit, any
additional RRA1 marker must admit a class with its observed
return time and BANK bit. RMB1 refines its VI_CONTROL reference
with uniquely resolved register returns and the RI_REFRESH bit
where present. Its later confirmation remains a separate witness.
The RMB1 slot check applies to the original profiles 0–7.

In half CPU clocks, the issue correction is `S = (0, -1, 1)` by
DPC phase modulo three. Subtract `S` from the doubled RAM issue
time before projecting its age `U`. The observed hold is 54 RCP
slots with a clean refreshed group and 56 when it contains a dirty
member. For the original RRA1 and RMB1 packets the scorer uses
the fixed trace page's dirty mask `0x0400`. This gives the original
54 slots for new BANK 0 and 56 for new BANK 1. Before the
cutoff there is no wait. After it, one three-half-clock slot is
consumed per step of `floor(U / 3)` through the hold. The CPU
observes `ceil((B + 3n - S) / 2)` for `n` skipped slots.
The RRA1 bases `B` are 80, 74 and 71 for allocating SW, cold LW
and uncached LW, plus 15 for the adjacent-page arms. A resident
LW costs four CPU clocks throughout. RMB1 uses base 69.

For RMB1 the register issue interval also determines the hold.
The RI reads and VI_CONTROL add one, two or three slots at
preceding slots −6, −5 or −4. RI_REFRESH, RI_SELECT and
RI_BANK_STATUS suppress the opportunity in slots −3 through −1.
VI_CONTROL instead adds zero, one or two slots there. The
checker projects a RAM age from the same register interval using
the measured issue gap and both phase corrections. It intersects
each register subinterval with the BANK outcome and the allowed
RAM age together.

An observed service count must encode an integer slot count at
its own phase. A visit passes when at least one age within its
independent interval allows that count and, for RMB1, its BANK
confirmation. The decoder distinguishes fully contained intervals
from boundary overlaps and contradictions. It keeps both quiet
possibilities, before the cutoff and at or after release. Each result uses the measured phase interval and the independent
register clock.

The capture mutation test takes the original qualification
directories. It replays their mailboxes, mutates the timing
stamps or BANK confirmation in individual raw packets, and
requires each changed visit to fail with the same fitted clock.

~~~sh
python3 -B tests/verify_ram_service_captures.py /path/to/rra1-run /path/to/rmb1-run \
    --output .codex-scratch/ram-service-verification
~~~

#### Dirty-group release crossover

#2497 selectors `0x1a` and `0x1b` run RRG1 in reciprocal order on
cold NTSC boots. Each order interleaves both BANK directions and
uses the RRA1 shared DPC phase reference. VI is stopped with
H_SYNC 2047 and V_SYNC 0. The timed uncached LW stays at
`0x80216240` and reads physical `0x1b2a00`. The clean-row primer
and distant, resident and RI marker controls share that sampler.

After the last alignment stamp, the sampler opens two different
2 KiB pages per 1 MiB region to clear row state left by the trace
stores. It then reads or stores the same value at donor words
`0x1b2a08`, `0x4a6200` and `0x5a6200` to control dirty bits
`0x0200`, `0x1000` and `0x2000`. Each visit uses the same final
primer. The sampler takes a pre-opportunity RI_BANK_STATUS read
at least 64 Count before the load and a post-opportunity read
after the first RI_REFRESH confirmation. It keeps the pre-read
and timed stamps in registers until both confirmations finish.
The guest checks the requested pre-mask, sample apertures, no new
post-mask bits, quiet and resident timings, phase and data guards.

The legacy arm retains the alignment stores' natural dirty state.
The crossed arms move those stores between physical `0x29f000`
and `0x1a6800` independently of the load address and omit both
status reads on separate visits. The full packet retains all
addresses, status words and Count brackets. The host fits
training and held-out markers independently of RAM timing and
reports the surviving hold lengths and signed control contrasts.
Active hold-law comparisons are observational.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 rrg1.z64 2497 0x1a
python3 -B tools/check_rra_dirty_group.py mailbox.bin --check --json visits.json
~~~

### Paired allocating stores across a BANK transition

RPA1 extends #2497 on direct cold NTSC boots using the RRA1
stopped VI setup (H_SYNC 2047 and V_SYNC 0). Each pair of
selectors runs the same visits in opposite order.

| Selectors | Replaced cache lines | Instruction slots from SW1 through the lead-up to SW2 |
| --- | --- | ---: |
| `0x12`, `0x13` | Clean | 18 |
| `0x14`, `0x15` | Clean | 24 |
| `0x16`, `0x17` | Clean | 36 |
| `0x18`, `0x19` | Dirty | 18 |

The 18-slot setting uses the instruction count from the DSR1
redirect route. Every slot between the two stores in RPA1 uses
only registers. SW2 has a fixed PC and writes to `0x801b2a10`,
16 bytes after SW1 in the same primed page. Each visit rebuilds
the cache state before the DPC gate. The first replacement uses
congruent victims at `0x801b0a00` and `0x801b0a10`. The four
arms use two cold stores, a cold SW1 followed by an omitted SW2,
a hot SW1 followed by a cold SW2, or a cold SW2 with SW1 omitted.
The ROM checks cache tags, target words, the surrounding guard
words, and victim writebacks before and after the explicit flush.

The ROM checks exact early and late costs for all six DPC phases.
With a nominal gap of `G` instruction slots, the prefix, hot and
lone arms take `G + (40, 41, 40)` CPU clocks in phase order modulo
three. The clean pair takes `G + (78, 78, 77)`. Dirty victims add
15 clocks to the quiet pair. Dense sweeps use phases 1 and 4,
covering both Count halves. The witnesses retain the pre-launch
RI_REFRESH brackets, the first post-read, both delayed confirmations,
and the subsequent polling brackets for each visit.

Unchanged RRA1 register-marker visits constrain the affine BANK
cutoff. The decoder withholds every fifth planned marker and the
last raw BANK bracket of each visit for independent checks.
Markers that retain the old BANK are reported separately. The
nominal interval schedules the local launch and labels successive
opportunities. Their fitted rate and epoch determine the ages
used to compare RAM costs.

The decoder first checks the prefix, hot and lone arms against
the isolated RRA1 slot law. A prefix closes two instruction
slots after its omitted SW2, so its measured span minus three
clocks gives the displacement from SW1 to the scheduled SW2
instruction. The paired span minus the prefix span plus three
gives the cost from that slot in the same convention as isolated
RRA1, including any wait before the second request reaches RAM.
The decoder uses this comparison when the
prefix and pair openings lie wholly within the same predicted
SW1 service window. It then computes SW2's phase and compares
the inferred cost with the isolated prediction for SW2's own
age and actual BANK direction. Cross-BANK pairs must share a
DPC phase and fit within the same corrected RCP slot. Swept
pair costs and unresolved boundaries remain observations.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 rpa1.z64 2497 0x12
python3 -B tools/check_ri_paired_allocation.py mailbox.bin --check --json rpa1.json
~~~

### Low and high reads in the RI_REFRESH poll

#4003 runs on a cold NTSC scope boot with an Expansion Pak. Parameter
`0` exports `RAH1`, the last low read and first high read from the
#1588 anchor loop. The copied loop retains the fixed LW and branch PCs,
the load-use gap, the AND-to-branch dependency, and the 13-Count branch
and compensation. Its seen-low delay slot retains the raw RI word. The
tap saves the low opening and first return from the original service
difference, the optional low delay-slot stamp on the compensation path,
and both high return stamps. The existing stamps cannot resolve the CPU
half of each low/high read. The snapshot runs after the first high read
and before the original validator. The untouched #1588 scope is the
independent control.

The two console boots kept the 17-Count issue gap on all 240 tapped
visits. The final low read returned at 12 or 13 Count. The first high
read returned at 12–15 Count. The original rule substitutes the second
high stamp for a first return of 12 Count, giving the existing
30–32 Count aperture. The tap scores the original anchor verdict,
the exact issue gap, the aperture, and the raw low/high BANK values.

Parameters `1` and `2` export `RAD1` in opposite orders. Each parks
VI at H_SYNC 3093 and crosses an empty field before stopping scanout.
The sampler uses the guarded DPC phase origin, measures both BANK
directions in all six CPU-clock phases, and runs four schedules at each
offset from the next predicted opportunity. Each schedule places either
a real RI_REFRESH predecessor or a sham at the same scheduled issue.
The target uses either an adjacent OR or an independent ADDIU followed by
a dependent AND. The target LW has a fixed PC. The two arms share its
opening and closing sites. The predecessor opening and closing triplets
recover the target opening half through the known intervening instruction
slots. The packet records the actual target phase and gap when the
predecessor stretches. The uncached prime and the pre-BANK witness
stores complete before the DPC gate. The timed segment uses warmed
instructions and registers through the target closing triplet.

The quiet and late controls score a 34-CPU-clock gap from the predecessor
slot to the target. Target service takes 25 or 26 CPU clocks with the
separated consumer and exactly one more with the adjacent OR, at every
quiet and late phase with either predecessor. Near the edge, use the
neighboring BANK brackets to project the opportunity and the read about
192 Count later to check whether BANK changed. The decoder holds out
the brackets from every fifth visit when fitting the clock. These
near-edge values are observations. The guest scores the schedule,
timestamp spacing, read metadata, and data dependencies.

In 40 directed visits across the two console boots, the target issued
after the fitted opportunity and still read old BANK. All 40 had a real
predecessor, whose old-BANK read added three CPU clocks and moved the
target to a 37-clock gap. BANK was still old at the later confirmation.
These visits occurred with both consumers and in both BANK directions.
They show that a separated consumer can still stretch near refresh, and
that prior RI traffic can change BANK behavior beyond the target's own
return. Treat the directed opportunity intervals as bounds, with
sub-cycle cutoff placement unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 anchor-tap.z64 4003 0
python3 -B tools/scope_mailbox.py select accu64.z64 anchor-directed.z64 4003 1
python3 -B tools/check_ri_anchor_service.py mailbox.bin --check --json anchor.json
```

### BANK visibility and single-load RAM admission

Parameters `0x0a` and `0x0b` of #2497 run the RSA1 sweep in opposite
orders. Parameter `0x0c` exports its compact schedule. On NTSC with an
Expansion Pak, the Default row runs the compact checks before its RCS1
measurement. The VI runs freely with H_SYNC and both LEAP halves at 2047,
H_START closed, and V_START empty. Refresh stays enabled and the fixture
checks that DMA engines are idle.

Each visit uses the same warmed instruction slot. The observer first loads
a word in a common displaced page, then primes the target page, the displaced
page, or an address on the expansion device. Both reads occur well before
the timed observation, with register-only timing gates between them. The
single timed instruction is an RI_REFRESH read, an uncached RAM load with
immediate dependent use, or a register operation that preserves the same
instruction schedule. The Count triplets identify the realized opening and
the dependent completion to one CPU clock. The packet retains the DPC
origin, each scheduled and realized opening, the prime and return values,
both BANK directions, and the untouched post-sweep anchor samples.

The pre- and post-sweep anchor polls each run through one diagnostic
BANK transition before retaining the four fitted anchors. Version 3
appends those two warm-up brackets after the visit records. The
decoder splits each bracket into the old read, gap and new read.
These widths are observations.

The fitter intersects the exact integer drift bounds from every
pair of retained anchors before checking the existing 768-rate
capacity. For anchors at lines `i < j`, a rate is possible when
their epoch intervals overlap. The difference between the right
anchor's lower bound and the left anchor's upper bound gives the
inclusive lower rate after division by `j - i` and rounding up.
The other endpoints give the inclusive upper rate after rounding
down. Training probes still constrain the surviving epochs per
BANK direction and CPU/RCP residue, and the withheld probes still
score separately.

The BANK brackets constrain the line period. Each visit
also observes BANK after warming the worker and before the row reset,
then observes it again after the measured load. The starting state
selects the next direction locally. If the warmed sampler reaches its
first gate late, it schedules the same visit on a later line before
any measured work begins. An opportunity can leave BANK unchanged,
so the fit uses witnessed transitions and
retains the full range of compatible cutoffs for each direction and
CPU/RCP residue. When the witnesses show an unchanged BANK, a timed RI
read must return that state. The RAM visit still checks payload and any
applicable quiet flank. The packet retains both local witnesses. The training and withheld
probes are interleaved with the RAM visits. Withheld probes are checked
where every compatible fit predicts the same result. The decoder labels
cutoff straddlers explicitly. It reports observed RAM onset and release
intervals independently of the BANK read cutoff. The masked VI Cause
comparison in BSC1 (#2855) uses its own VI geometry and reference.

The ROM checks every resident sham at three CPU clocks. For RAM offers
entirely in a quiet flank it checks the dependent return by residue. The
same-page prime gives 35 or 36 CPU clocks. The displaced-page and
expansion-device primes give 43 or 44 clocks. In the interior, the ROM
requires extra wait and checks its projected end against the fitted BANK
cutoff. Both directions and every arm must witness the early flank,
interior, and late flank. Visits whose uncertainty reaches a knee
remain in the capture. The compact schedule includes six-clock steps
from −4 through +20 around the +14 cut and from +28 through +82
around the +46 cut. These offers cover shifts in the fitted BANK
cutoff while preserving the CPU/RCP residue within each sequence
and offering interior openings when an adjacent interval reaches a knee.
The fixture restores
the VI registers and the four RAM words before returning.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rsa1.z64 2497 0x0a
python3 -B tools/check_ri_strobe_admission.py mailbox.bin --check --rows
```

### RAM service when RI traffic suppresses a BANK change

#4004 (RMB1) is a cold NTSC scope for the Expansion Pak console with
the normal optimized RI_REFRESH word. It reuses ROS1's warmed fixed
LW and OR sequence, H_SYNC 3093, LEAP, empty field and stopped VI.
The guarded DPC Count origin is read before the final video park.
The gate keeps the free-running Count epoch and recovers the CPU
half on both sides of the register return. The six arms read
RI_REFRESH, RI_SELECT, RI_BANK_STATUS, VI_CONTROL and MI_VERSION,
or substitute a register-only sham. The target instruction address
and the surrounding sequence are common to all arms.

Selectors 0 and 1 take register-only observations with different
neighbor BANK polling cadences and opposite visit orders. Selector
6 holds the forward order and shortens just the polling loop.
Selector 7 replaces the intervening polling with an independent
confirmation after the next nominal opportunity. The first
confirmation is about 192 Count after the target opportunity. The
warmed observer then brackets subsequent changes. The decoder
estimates the period from these outer brackets and uses the
independent VI_CONTROL timing to constrain the cutoff. A late
transition inside the target opportunity is retained outside the
reference fit. Slots with conflicting phase evidence remain
ambiguous.

Selectors 2–5 place a single uncached read of the primed RAM word
after the register return, at 0, 12, 32 and 96 extra CPU clocks
of fixed runway. The same RAM PC and adjacent dependent
consumer operate in every timed arm. Closing Count stamps from
the register load establish the half at the RAM opening through
the known intervening slots. A second triplet times the RAM
return. The sampler keeps all timed data in registers through
the first independent confirmation. Cache warming, row prime,
RAM address, target and confirmation apertures travel in the raw
packet or its header. [VR4300 manual §§5.4.4 and 6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)

The ROM scores the Count/phase and BANK witnesses, read values,
quiet register and RAM costs, and the exact quiet RAM cost
conditional on an independently witnessed retained BANK. At the
shortest runway, a VI_CONTROL return with the same three extra
clocks must still leave RAM blocked above its quiet phase cost.
At the longest runway that VI_CONTROL arm must return at the
quiet RAM cost. Intermediate near-edge costs and subslots remain
available for diagnosis in the raw packet. The RI_BANK_STATUS
arm records its full status word. This scope measures one
read-only RAM successor and leaves the deliberately dirty
two-group restoration experiment open.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rmb-short.z64 4004 2
python3 -B tools/check_ri_missed_bank.py mailbox.bin --check --json rmb-short.json
```

#### RMB1 successor address and BANK direction

Selectors `8`–`f` run forward and reverse at physical `0x1a6200`,
`0x4a6200`, `0x5a6200` and `0x6a6200` respectively. The
successor and its uncached primer share an address. All four
placements use the same low address bits, store pattern, instruction
PCs, opening triplets and shortest issue gap. The original
successor-gap selectors `2`–`5` retain their own address and timing.

Outside the timed sweep, an RBS1-style same-value store identifies
the dirty-status bit. An uncached read of the row displaced by
`0x800` clears that bit, and a read of the target primes it clean.
Separate spot samples cross each BANK direction with the target
dirty. They retain the phase that clears the measured bit without
polling during that refresh opportunity. Read-only MI unicast
observations record the base and expansion device identifiers.

The timed sweep crosses RI_REFRESH, VI_CONTROL, MI_VERSION and a
register-only sham with both BANK directions and all six guarded
DPC phases. The VI marker visits retain the preceding instruction
and replace the RAM successor with the existing sham. Marker
training bounds the continuous opportunity clock, and withheld
markers check the cutoff slots. Only samples with independently
resolved interior RAM issue ages enter the MI and sham release fit.
The three earlier register slots and adjacent slots keep their
raw Count and return timing. CP0 Count increments every two CPU
clocks. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM fits one shared clock for both directions and two
returning CPU residues for each direction. Each release constraint
allows one RCP slot of sub-slot uncertainty. Withheld RAM returns
must admit that same model, and the two directional release
intervals must be ordered for both residues. The decoder preserves
per-address fits and signed RI/VI preceding-slot estimates.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rmb-bank.z64 4004 8
python3 -B tools/check_ri_missed_bank.py mailbox.bin --check --json rmb-bank.json
```

[Original-console qualification](qualification/timing-state.md#rmb1-successor-address-and-bank-direction)

## BANK phase across the automatic refresh gate

ID 2532 (RFG1) runs on NTSC with the video interface stopped and SP,
DP, AI, PI and SI idle. The [shared refresh guard](cpu.md#refresh-free-memory-baselines)
sets H_SYNC and both LEAP halves to 1023, witnesses its normal 512-edge
sweep, and restores the inherited horizontal registers on exit. Each
visit opens a guarded enabled window and takes a fresh rising BANK
bracket. The scratch sampler holds the VI registers fixed throughout
the visit. The RCP reference defines the RI_REFRESH enable and BANK
fields and the relation between H_SYNC and LEAP. CP0 Count runs at half
the CPU clock. [RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The sampler projects the 986-Count line period from that bracket.
It places the last pre-pause edge four or five lines after the guard
witness to exercise both BANK polarities. From that predicted edge,
the two within-line schedules open at +246 and close at +492 or +738
Count. The crossing schedule opens at +738 and closes at +1232.
Each schedule runs as an idle control, an enabled-to-enabled sham
and a gated visit. The two stores in the gated visit change only the
enable bit and restore the settled BANK word saved before opening.
The sham stores echo the settled live BANK at each gate.

The sampler warms its complete copied code image before sampling.
It spaces RI reads 123 Count apart, using a grid offset from the
expected BANK transitions. Each read keeps its own Count bracket
and raw RI word. A consecutive pair with different BANK values
encloses a transition. The ROM checks register readback, pause length,
BANK parity at both stores, the omitted opportunity in the crossing
visit and the pre-to-post phase. Each enabled edge must admit the
same phase relative to the guard witness, with allowance for the
two clocks and read uncertainty. This comparison uses relative Count
and allows wrap. BANK parity is checked independently of the signed
phase residuals.

Default visits all three schedules in all three arms and both
polarities. `RUN 2532 00000001` also visits the same arms in reverse
order with the RI read grid moved by +16 Count. `RAW 2532` exports
the brackets, store readbacks, signed phase residuals and per-visit
checks. The result describes phase continuity during a brief gate
on an already running console. The absolute phase at power-on
remains unknown.

```sh
python3 tools/scope_mailbox.py select accu64.z64 rfg1.z64 2532 1
python3 tools/check_ri_refresh_gate.py raw.bin --check
```

[Original-console and emulator results](qualification/timing-state.md#rfg1-blank-hsync-during-refresh-gating)

## Refresh disable at the BANK edge

**Expected hang.** Run #2873 (RHE1) individually on NTSC after saving
other results. Default, ALL and FAST skip it. A bus stall can prevent
exception recovery and leave automatic refresh disabled. Power-cycle
the console after a stall. Use a fresh boot for each challenge.

| USB command | Purpose |
| --- | --- |
| `RUN 2873 00000001` | Interior control. Require 65 completed visits. |
| `RUN 2873` | Deliberately place the disable around a BANK edge. Expect a possible hard stop. |
| `RAW 2873` | Retrieve the packet if the selection returned. |

As in [RFG1](#bank-phase-across-the-automatic-refresh-gate), the runner
parks VI and the guard checks the other bus clients. RHE1 keeps both LEAP
halves and H_SYNC at 1023. No PIF exchange or DMA is needed in the aperture. After the
attempt marker the guard brackets a rising BANK transition. The sampler
uses the midpoint plus three nominal periods of 986 Count as its origin.
It warms the complete image before issuing the RI load at +470 (control)
or +970 (challenge), stepping outwards by 1 Count through ±32. The same
instructions clear bit 17, read back, wait in registers until +17100,
read RI again, set bit 17 and read back. Thus the control holds refresh
off about 500 Count longer. Both use the same interior recovery target,
338 Count past the 17th projected opportunity. Each returning visit
finishes a 512-edge recovery sweep.

USB and ISViewer emit `RHETRY id control index age` before acquiring
the anchor. `RHERET` gives the index, lower and upper edge stamps and
origin (hex), then five decimal offsets from the origin and three raw
hex RI words. The offsets mark the read opening, disable store issue,
disabled readback completion, enable store issue and enabled readback
completion. Only a completed return
provides timing evidence. A stop after a return and before the next
attempt leaves the following setup unresolved. The projected
edge has uncertainty from the bracket, RI read latency and clock drift.
The CPU cannot supply a last-store stamp after losing the bus. If every
challenge returns, the ROM reports the observed count. There is no
minimum hang rate or software loop simulating a stall.

The big-endian RHE1 v1 packet starts with five words (magic, version,
control, returned count, errors). Each of 65 rows contains the requested
age, both anchor stamps, origin, the five **absolute** Count stamps and
the three RI words in the order above. Subtract modulo 2³². Only the
returned prefix contains measured rows.

## Stock refresh near a queued SP read

#4031 RPN1 samples one uncached CPU demand and one tagged short SP
read around the expected falling BANK boundary. Stock automatic
refresh stays enabled. Each SP source has two placements that differ
only in A11. The owner and short read use either the CPU's row or
the adjacent row. A CPU command can launch a guarded 1,536-byte SP DMA
before the RSP leaves HALT. The short read can then arrive near the
candidate boundary or queue before it. The owner-only and empty
arms use the same command slots with the unused operation annulled.

The sampler copies its complete CPU image to `0x801ea000` and
preloads its instruction lines. It touches the fixed cached live
record at `0x801eb000` before acquiring the timing reference.
After crossing an empty vertical window the fixture stops VI.
Three parked observations bracket rising, falling, then rising
BANK. The sampler acquires fresh anchors before arming devices if
the earlier brackets span more than the calibrated adjacent-edge
interval. It projects the next falling boundary using the first
rise-to-fall interval and the final rising bracket. Separate
one-read idle visits retain the timing and observed BANK level
on both sides of that projection. The guarded DPC Count origin
and triplets establish the CPU phase at each actual command and
load slot.
[Programmed-delay and stock BANK controls](#programmed-ri-refresh-delays)

The last priming load opens the CPU and owner row before the
long command. From the first offer through the timed interval
the CPU uses its warmed instruction image, cached live state,
and the chosen demand instruction. The register-only demand sham
uses the same sampled slot. The RSP offers the short read at a
fixed IMEM instruction and takes one local sample per visit.
Sample selections include the follower, the incumbent tail,
two words around an intermediate line boundary, and DMA_FULL.
The RSP marker follows the selected sample. An offer donor
replaces the follower command with a signal. A tap donor replaces
the observation with a register operation and keeps the DMA
commands in place. Both visits poll Cause.IP2 immediately after
releasing the RSP, before the scheduled tap, with no CPU demand.

The terminal DMA, payload, raw interrupt and ACK checks follow
the timed observations. RI configuration and BANK are retained
outside the live observations. BANK endpoint parity gives only the
two observed levels. Quiet edge projections and old/new data cuts
give bounds on the externally visible effects of refresh.
[Original-console qualification](qualification/timing-state.md#rpn1-stock-refresh-near-a-queued-sp-read)

### Guarded refresh pause at the RPN1 handoff

#4031 selectors `04` and `05` run reciprocal cold-only visits.
They compare a short solo read, a solo incumbent, and an incumbent
with a queued short read. Stock, elapsed-sham and paused visits
use RPN1's fixed CPU launch, RSP command and local tap slots.
The same-row and crossed-row visits keep the original source
placements, CPU priming read and guarded DPC Count origin.

The stock visit projects the fall from three live BANK brackets.
The other two visits use six stock cadence pilots and a fresh
rising BANK bracket at the unmodified horizontal period. The
shared interior guard allows the possible preceding refresh to
settle, then bounds the disable store from the last old sample.
The elapsed sham leaves refresh enabled and uses the same admission
and forecast. An invalid opening fails before SP launch. The fixture
restores and verifies RI configuration before device cleanup or
guard reads. Exception recovery restores refresh before delegating
to the enclosing handler.

Coarse and denser one-shot cuts sample the incumbent midpoint,
tail and follower word in separate visits. An early queue-full
sample checks follower admission, and the terminal checks cover data,
DMA cursors, guards and ACKs. Marker donors record the matched
command and sample apertures. The CPU uses only Count and Cause
during the scored interval, then gives the device a Count-only
drain before sampling terminal SP state. BANK is a phase reference.
External burst order and the time of physical refresh service
remain unresolved by these taps.
[RI_REFRESH register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rpn-pause.z64 4031 4
python3 -B tools/check_rpn_refresh_pause.py mailbox.bin --check --json rpn-pause.json
```
