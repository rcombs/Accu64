# Peripheral contention qualification

[Qualification overview](../qualification.md) · [Test documentation](../contention.md)

## Short SI paired timing

Warm ALL on original NTSC hardware measured −313 Count in #870
against its −310 floor. That pair combined the longest control
(112,229 Count) with the shortest SI treatment (111,916 Count).
The stock resident image and test overlays match the passing main
build after aligning the displayed revision.

A same-boot diagnostic kept all 32 visits and timestamped the next
refresh BANK transition after the devices had drained. All 16 pairs
matched BANK parity at the scheduled scanline. One pair still had
separate offer-age brackets projected onto the stock refresh period.
The two elapsed extrema remain observations in #870 and #871.
The original overlap, completion, CPU pointer, and SI payload checks
still apply to every visit in both arm orders.

## VI and AI offer phase

The first DWO1 release candidate measured −47 Count in #810 in both
cold Default and warm ALL against the existing −32 Count floor.
The exact-main comparison measured −7 Count in both batches.
Both builds had the same linked address for the original mixed
sampler and used separate, unanchored offers in the VI-plus-AI
cohort.

The repaired cohort uses the existing fixed scratch sampler at
`0x80203f00`. It writes AI_DRAM_ADDR in both arms and checks the
overlapping offer-opening brackets relative to the same rising
refresh BANK edge. The quiet arm keeps the FIFO empty. Both focused
boots measure −11 Count against the existing −32…+96 Count bounds.
In the relocated control the linked sampler source moves from
`0x8008c960` to `0x8008c9e0`. The scratch execution address stays
fixed. The release archive retains both ROMs, the source-layout
control, and the baseline and candidate reports.

The integrated [DWO1 release](cpu.md#dwo1-dense-word-stores-and-vi-origin)
gives −11 Count in both full-suite batches and passes all other
Default rows.

## VI and AI paired load timing

VAP1 (#810 parameter 1) uses the same fixed sampler, pointer ring,
silent AI buffer and 16-coordinate forward/reverse grid as Default.
Both scored captures used direct SummerCart64 NTSC boots with an
Expansion Pak and the neutral four-port fixture, seeded with the
same 4 Kbit EEPROM as the earlier landing. Each passed all 64 visits.

| Capture | Control Count | Treatment Count | Original paired delta | Joint RI/VI comparisons | Joint delta |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cold A | 1074–1120 | 1074–1133 | −11…+19 | 31 | −8…+23 |
| Cold B | 1074–1124 | 1074–1122 | −13…+16 | 31 | −7…+14 |
| Reference ares | 1189–1246 | 1185–1262 | −22…+46 | 32 | −35…+42 |
| Reference Mupen64Plus | 1067–1124 | 1067–1121 | −7…+10 | 32 | −3…+9 |

Each cold boot has 32 overlapping RI-relative offer gates. In the
original visit order, the load opening of the two arms lies on
different scanlines. Pairing across reciprocal orders recovers
31 overlaps of both the actual RI-relative opening and the
VI-relative opening on each boot. The first control visit takes the
additional scanline on both cold boots and has no joint pair. On
hardware coordinate 11 has spans of 1115–1133 Count across both arms,
while coordinates 0–10 and 12–15 have spans of 1074–1099. That longer
coordinate occurs in both arms when the load train extends across a
scanline edge. The joint comparisons still span both signs after
aligning within the measured opening brackets.

#806–809 score the conservative absolute 1040–1170 Count interval.
It covers the earlier landing, both phase-bearing scout captures
and the scored captures, including coordinate 11. The signed limits
of #810 and #811 remain −32…+96 Count. VAP1 checks the absolute extrema
in the scoped ROM as well. On the exact scoped ROM, ares passes the
original delta window and misses the absolute ceiling by up to
92 Count. Mupen64Plus passes both. Fine coordinate differences remain
diagnostic because the joint brackets still admit CPU/VI phase
variation.

At the same coordinate, order and arm, 53 and 54 ares observations
overlap both physical opening brackets on the two boots. Their signed
native-minus-console differences are +53…+185 and +64…+179 Count.
Mupen64Plus overlaps 63 on each boot and differs by −25…+4 and
−26…+5 Count.

The six warm Default dispatches each passed and took 845–858 ms
from USB dispatch to the test end marker. Three warm VAP1 captures
each passed 64 visits and yielded all 32 joint comparisons.
Warm #804, #816 and #870 passed their existing timing bounds.

The archive keyed by selected ROM SHA-256
`0fcecb352c72ce7819a3a461acfbc5ae64c6d0dbfcff26e6c5a5e5f6473a9030`
contains the raw and decoded phase packets, seed, prior landing
comparison, ROMs, and exact component and build receipts. The addressed
request SHA-256 is
`48617824262bd462710491825f875d041b3166b6ef943a5a17fbce9ec606478e`.

## MBC1 non-RDRAM bus and SP-local timing

Source `0920f90f` on main `c232d3df` used pinned libdragon
`e356bf3f56f7` with no test exclusions. The tested ROM SHA-256 is
`5a19f72319ff7f5536108cf2487cf6994243f7c06382b77a6d613008c1f464fd`.
The physical fixture used an original NTSC N64 with Expansion Pak,
direct SummerCart64 boot, four neutral controllers and an isolated
4 Kbit EEPROM seed.

Both cold boots passed all five MBC1 profiles with 244 Default,
2,304 phase-matrix, 1,020 ordered-read, 850 requester, and 2,120
SP-local visits per boot. Cold Default and same-boot warm ALL
each reported 1,406 rows, 257 expected skips and zero failures.
Five guarded Default visits took 71.58–73.51 ms including loading
the overlay, setup, scoring and cleanup.

| CPU target and cut | Quiet Count | With peer Count |
| --- | ---: | ---: |
| DMEM or unused IMEM, +32 | 16 | 48–49 with SP DMA |
| MI_INTR, +32 | 8 | 8 with SP DMA |
| RI_REFRESH, +32 | 13 | 13 with SP DMA |
| Cartridge header, +64 | 109 | 15 with PI DMA |
| PIF data, +128 | 995–1,007 | 9,054–9,095 with SI RD64B |

The cartridge overlap returns the active PI source word and sets
PI_ERROR while DMA remains active. The source payload guards pass.
The PIF read retains the same data. The DPC mapped address tag
aliases to the guarded 24-bit list, and XBUS reaches its separate
DMEM list.

The reciprocal DMEM producer/consumer visits cross between +16
and +32. The RSP reads the CPU's new tag at +16 and the old tag at
+32. The reciprocal CPU load reads old at +16 and new at +32.

Both boots reproduce two forward-order incoming-DMA cursor
contrasts at RSP slot 44. The interior DMEM load with CPU opening
+36…+38 and the SP_STATUS load with opening +41…+43 each show
+128 bytes against +320 in the dry arm. The matching uses each
boot's opening phase, release width and RI sample. The phase
labels themselves differ between boots. BUSY remains high at
slot 41 in each pair. The SP_STATUS and dry Cause reads agree at
+79…+83 on both boots. The interior DMEM load pushes its Cause
observation later. The outgoing-DMA IMEM case reproduces +256
bytes against +320 at the +46…+48 CPU opening, and the outgoing
SP_STATUS case shows the opposite signed direction at +41…+43.
The dry control itself sees +128 at incoming age 56 and outgoing
age 38. The outgoing MI_INTR and disjoint store visits also see
+128 at age 144, with Cause.IP2 already set before the CPU
access. All 49 incomplete cursors have different RI endpoint
words, as do 1,108 terminal cursors. The paired differences
therefore leave refresh phase and DMA retirement unresolved.
The 80 equal-aperture Cause comparisons in the resident RSP
arms agree with the register-only control.

The initial integrated layout shifted libdragon's console-type word
from `0x8007c754` to `0x8007c8d4`, aliasing #1576's live edge
word at `0x801a08d4`. The loop read the console type through
`TICKS_FROM_MS(20)` and the trace word on every poll after SIG1.
The affected DMA leg moved the first manual drain to
+276,388…+276,543 Count across cold and warm batches. The other
arms drained around +245,600…+245,780. Exact main passed both
batches in the same lease. The repair retains the conflicting
addresses and uses an immediate Count timeout. The original #1576
bounds and checks pass cold and warm in the repaired build.

An expanded-matrix control reproduced the RI observer hazard with
a single CPU RI_REFRESH load during mapped DPC intake. The opening
was +66…+68 Count from DPC END. The observed cursor was +240 of
896 bytes and FullSync timed out. The exact failure packet has
SHA-256 `9bdd03f003cf95fb75a8201342d142017c4b55aba747df95fff621bbcea1574b`.
Version 3 brackets RI around SP DMA and DPC work and retains timed
register comparisons in the other apertures.

The guarded release uses source `52a3fc39` on main `afea4ad1`
and ROM SHA-256
`f4fd8c965b77e994c46d8b8f2a47586e0fabdf04729e152242f744359b8a0dd7`.
Cold Default, warm ALL and warm overlay shuffle each complete
1,406 rows with zero failures and 257 expected skips. The guarded
profiles pass on two independent cold boots with 238 Default,
2,268 phase-matrix, 1,018 ordered-read, 850 requester and 2,120
SP-local arms per boot. Three guarded Default
repeats take 71.42–73.34 ms. The host suite runs 178 checks with
nine optional skips.

The two sealed reference stacks under lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`
keep the 2,304 matrix visits and their functional witnesses. At
+128, the SI-active PIF read takes 12 Count in ares and 2 in Mupen.
In the independent 2,120-visit SP-local profile, ares exposes a
new consumer tag in eight old-tag visits. Mupen exposes an
outgoing cursor of `0x140` in all 360 outgoing visits, outside
the physical destination range.

The archives keyed by the two integrated ROM digests include the ELF,
exact-main comparison, failing layout control, reciprocal scoped
packets, decoder and sealed emulator component receipts.
[Test setup and selectors](../contention.md#non-rdram-register-and-requester-pairs).

## Mixed-device and refresh contention flake repair

Candidate `c740fe02` on main `ce9c64dd` uses pinned libdragon
`e356bf3f56f7` and no build-time exclusions. The tested ROM SHA-256 is
`b2a7960387df80225c41a8390b5f07b0268ff06da3aeca34ecce2717fc719df0`.
Cold Default, same-boot warm `ALL` and `SHUFFLE 1` each reported
1,382 rows with 256 expected skips, zero failures and zero unexpected
skips on the NTSC N64 with Expansion Pak, direct SummerCart64 boot,
four neutral controllers and an isolated 4 Kbit EEPROM seed.

| Row | Cold | Warm | Shuffled |
| --- | ---: | ---: | ---: |
| 817 | 52 | 28 | 41 |
| 822 | −199 | −199 | −198 |
| 1228 | 500 | 500 | 500 |
| 1229 | 550 | 550 | 550 |

Exact main previously measured 77 Count against the 64-Count ceiling
in #817. Archived exact main measured −250 and −254 Count against
the −245 floor in #822. The revised mixed-device cohorts keep the
existing bands, establish a common offer phase after a rising BANK
edge, and check both launch-age brackets. Scoped repeats at two code
placements measured 26–41 Count in #817 and −212…−185 Count in #822.

The prior RDP sampler's completion brackets spanned 221–241 Count
per arm on the same fixture. The new matched sweeps at both code
placements measured 16-Count brackets per arm. The full-sweep minimum
difference was bracketed within 483–522 Count and the maximum
within 531–573 Count. Both RDP grades use these completion witnesses
with the existing payload and cursor guards. The RDP tests passed
all repeats at both placements.

The host suite ran 170 tests with nine optional skips. The original
comparison, both placement controls and full-suite transcripts are
in the hardware archive keyed by the tested ROM digest.

## Matched refresh phase for SP DMA and target refill

Candidate `b6c9fa5f` on main `190eceda` uses pinned libdragon
`e356bf3f56f7` with no build-time exclusions. The tested ROM SHA-256 is
`19b3950246a1e8c308690b70847b32c3cce78549da6e2786d19febcada63a808`.
Cold Default and same-boot warm `ALL` each reported 1,382 rows with 256
expected skips, zero failures and zero unexpected skips. The original NTSC
console used an Expansion Pak, direct SummerCart64 boot, four neutral
controllers and an isolated 4 Kbit EEPROM seed. The clean gate skipped
booting the prepared main control.

The matched SP read minimum was bracketed by 249–302 Count
cold and 249–303 warm. The paired maximum was 307–361
cold and 307–361 warm. #1216, #1217, #1222, #1223 and #1556
passed both batches. Both #822 grades passed with the existing band.
The host suite ran 170 tests with nine optional skips.

The prior `9a5f8b59` warm report exposed the old #1216 band's dependency
on the first complete poll. Its matched-phase interval was 256–309 Count
against the previous 160–250 Count band. The full sweeps and compact
captures support the new 235–320 Count band for the phase-matched minimum.

The archive keyed by the tested ROM digest contains the ROMs, full USB
transcripts and refresh-witness verification.

## Short SP DMA control-register interlock

Source `78087f24` with libdragon `e356bf3f56f7` qualified ISD1
and ISR1 in the integrated ROM. The handoff at intake and before
qualification had SHA-256
`db8c2780bea13160875fdddbb18c9ef8961517f9c7539d21eb4576de1798fc9e`.

ISD1 (`RUN 1507 00000084`) uses scope ROM
`8e6bf3322a40aedb1627d19b61a752c98d16b514ce8249384583d56815c5e670`.
Each direct cold NTSC SummerCart64 boot with Expansion Pak passed
all 1,422 visits. The raw packet hashes are
`0ab295f04bb7d4dd65daac20749fab3f22eb9d22d0e112e40173de7a58949633`
and `70937c1af6bd4ec7b594599b495b3d31fcfec0f58e57c15dc1c1cc6bda0cf257`.
Both boots give the following first new-word slots.

| Register writes before RD_LEN | Before-LW STATUS enabled, bracket / word-first or word-only | Before-LW STATUS replaced by NOP, all orders |
| --- | ---: | ---: |
| Adjacent DRAM_ADDR | 18 / 19 | 19 |
| DRAM_ADDR then NOP | 20 / 21 | 21 |
| DRAM_ADDR then SIG0 | 18 / 19 | 19 |

The two-slot shift from the intervening NOP survives removal of the
STATUS write at LW−3. The one-slot contrast between observer orders
disappears. DMA_BUSY and SP_STATUS show the same distinction. Separate
DRAM_ADDR visits see source +8 at all sampled gaps, including early
old-word gaps. Independent SIG2 visits see clear at the +210
programmed cut and set at +220. Their actual CPU read brackets
overlap, leaving the smaller terminal issue difference unresolved.

| DSV5 parked CPU tap, programmed Count | Returned DMEM word | Separate STATUS | Signed DMEM LW minus register-sham duration |
| ---: | --- | --- | ---: |
| +196 | Old | BUSY | +13…+14 Count |
| +198 | New | BUSY | +27…+28 Count |
| +216 | New | Clear | +13…+14 Count |

The CPU samples use the original `LW; SYNC; MFC0 Count` close.
Opening stamps differ by at most one Count in these pairs. The
STATUS witness is a separate launch, with no implication that its
BUSY value was sampled after the DMEM load. The independent DSV4
settled-page witness remains the grant-order control.

ISR1 (`RUN 1508 00000006`) uses scope ROM
`6192ff1c0fc6f74d1afb7254fb59ec66e511cbf828f2b7109b4a12cf93973649`.
Both direct cold boots passed all 1,128 visits. Raw packet hashes are
`d0f09e9101aa0d948c3bdb2af6a51bcf4d17473ab6bd39cc31de4d5b1d4ee597`
and `931518106db71e94a10b3652ba17ffb6b048e016a63dc93572d3f90fade01958`.
With SET_SIG3 at LW−3, the earliest new word is at gap 15 for
the bracket and gap 16 for word-first and word-only. Replacing
SET_SIG3 with a NOP gives gap 16 for every order. All three
DRAM_ADDR schedules have these same earliest slots. The scopes
retain the later old-word observations, which extend to gap 22
in the final boots. Their independent cursor visits all read
source +8. Across both new profiles and boots, every new-word
observation with a later local BUSY read has BUSY clear.

ISR1's Cause marker visits bound the gap-16 marker at
+228…+241 Count from release and the gap-19 marker at
+233…+246 across the two boots. Signed order comparisons in
the raw report cross zero. These visits measure first Cause.IP2 after the RSP's marker.
The IRQ/ACK and final DMA checks are independent of the local
word observation.

Under reference lock
`df2222749f2de787993be80ca16539df2cab3b8ace1eb43829dfd2ab8dbe4f1a`,
selected ares passes both profiles' functional guards. ISD1 first
new words appear at 15, 16 and 16 for the three DRAM_ADDR paths,
respectively, with no effect from the before-LW STATUS write.
It returns the same CPU words and measures +20…+21 Count over
the +198 sham. ISR1 always sees its first new word at gap 16.
Selected Mupen returns the new word at the early slot 8 in
60 rows per profile and completes every visit. In ISD1 its
+196 returns already show the new word and its +198 tap adds
+14…+15 Count over the sham. On all ISR1 marker visits,
Cause.IP2 is already asserted when the guest first samples it.
The replay receipts preserve the different observation clocks.

## Short SP DMA word and BUSY retirement

The DSV6 scope `RUN 1507 00000080` completed 944 visits on each of
two direct cold NTSC SummerCart64 boots with Expansion Pak. Code
revision `c7020afa` uses libdragon `e356bf3f56f7`. The scope ROM
SHA-256 is `386b929cdaf28e119aa0b83019656f2f8f280b9da78acb59332726a404f548b1`.
The raw packet SHA-256 values are
`ce6aaf1dd9d35c3f3be0c5b07b8db7dbfb3e22e85f1b30bb61776f33d72dfbe7`
and `8510746f6c16cc8c0ca1015a4b7e39b28d72fbe130e757704143e48f02137988`.

| DSV6 local observer | Last old word | First new word |
| --- | ---: | ---: |
| DMA_BUSY or SP_STATUS bracketing the word | 17 | 18 |
| Same two register reads after the word | 18 | 19 |
| Word alone | 18 | 19 |

The transition bands hold for both reciprocal placements, parked
and live DPC, and both cold boots. At slot 18 the bracketing reads
see BUSY before the new word and clear afterward; the word-first
and word-only controls still see the old word. None of the 576
paired observations on either boot sees BUSY after a new word.
This leaves the edge order inside the instruction-slot bracket
unresolved. All 144 independent local DRAM_ADDR reads on each boot
show source +8, including slot 8 while the word control still
reads the old value.

Live END is +196…+200 Count from HALT release on the local visits.
Each boot has 409 parked/live local-visit pairs with intersecting
beam, release and scheduled START/END brackets. The sampled words,
BUSY bits and cursors agree within all of these pairs. The independent CPU STATUS
read sees BUSY in 34/80 and 36/80 visits respectively. Its positive
brackets span +190…+218 Count from release with DPC parked and
+203…+220 with DPC live. The CPU observer windows overlap.
The earlier 1,808-visit DSV4 settled-page witness remains the
grant-order control.

SBR1, the independent `RUN 1508 00000005` comparison, uses the
same code revision and a scope ROM SHA-256 of
`896da9d2d949c26398dbccd00ed9fde1b8651981a17311b9070ffca86cb70053`.

Both cold SBR1 boots completed 456 visits with zero guard flags. Their
raw packet SHA-256 values are
`1188853ddcff355770c2602e0b2b0838da47981f0c2adc28036076919eaba9b8`
and `d3e7ec16e2e858898e773b405bd6d1456eb88df853fdb6f966b526e0e9a537fb`.
The sampled words, BUSY bits and cursors agree across all 456
launch-matched pairs between boots. The last-old/first-new pairs are 15/16 with VI
format disabled and 20/21 with live 320-wide VI at half-line 192
and H_START zero. They hold for all three word observation orders.
All 76 independent local DRAM_ADDR reads per boot see source +8.
Every new-word sample has BUSY clear at the later local read.
The intermediate cartridge saw old data and BUSY on both direct
boots at the word-first gap-60 visit. The final variant keeps that
gap as an observation and checks a separate settled gap 192.

Selected ares completed both scopes with zero functional flags, but
DSV6's first new word appears at slot 16 in every order and its
independent CPU STATUS sweep sees BUSY at 8/80 apertures. Its
DSV6 beam brackets leave 22 and 26 matches by launch aperture,
of which 18 and 20 have the same observed tuple. For SBR1, 414
of 456 observation tuples match at intersecting
apertures on either boot. The enabled-blank first new word is
one slot early at slot 20.
Selected Mupen reaches the new word by the early slot 8 in both
scopes, with 40 DSV6 and 20 SBR1 early-word mismatches and no
DSV6 CPU BUSY observations. The native results use reference lock
`df2222749f2de787993be80ca16539df2cab3b8ace1eb43829dfd2ab8dbe4f1a`.
The raw packets and per-engine receipts retain both observations
and the actual launch apertures.

The intake handoff SHA-256 is
`944695e8cddfa3e2e2fffac2383b47c912c1a2669a0827a31d15a1ae9eb7a393`.
The handoff rechecked before qualification, including the ares
BUSY-hold versus CPU sampling-phase comparison, has SHA-256
`25cc2f747de156c18376805bc4aa28ab4e4866f5f21939a4df69286be293ef06`.

## Pre-offer RSP signal aperture

PSG1 completed 1,344 visits on each of two independent direct cold NTSC
SummerCart64 boots with an Expansion Pak. A third cold boot ran the
original DSV5 selector on the same build and completed its 1,200 visits.
The CPU and RSP worker addresses and instruction images match the
qualified DSV5 ELF. The code revision is `3e3e796d` and the scoped
ROM SHA-256 is
`28819c2db4afc2f05bddab7272c350fc4201c96da7f66d9c13c41884b8e2863b`.

| Visible CPU STATUS edge | DPC gate | DPC parked | DPC live |
| --- | ---: | ---: | ---: |
| SIG0 and first observed BUSY, independently decoded | +180 | +188…206 | +190…209 |
| SIG1 | +180 | +191…210 | +193…213 |
| SIG0 and first observed BUSY, independently decoded | +200 | +187…205 | +170…218 |
| SIG0, original SYNC tap | +200 | +187…205 | +169…218 |
| SIG0, dry slot replacing RD_LEN | +200 | +187…205 | +169…220 |

Bounds are Count from HALT release and span both boots. Each is
derived from closest pairs with intersecting beam and release apertures,
matching RI samples and, for live DPC, intersecting START and END
brackets. Individual live +180 SIG0 pairs span 15–16 Count, compared
with 45–46 Count at +200. The compact STATUS tap itself takes
12–15 Count and the original tap takes 12–14. The two read forms
keep their own observations.

Neither boot observed a STATUS word with SIG0 set and BUSY, FULL and
SIG1 all clear in the active-DMA visits. Each recorded 40 visits with
CPU BUSY observed between the two RSP markers around slot 13 and
an old word saved by that local load. Eight have live DPC and 32
have parked DPC. Separate CPU DMEM visits place the first new word
in +169…228 Count live and +187…224 Count parked. These witnesses
leave the relative order of internal DMA issue and CPU-visible SIG0
unresolved.

Both selected emulators complete all 1,344 visits. Among matched
active-DMA STATUS cuts with hardware SIG0 clear, ares has SIG0 set
in 104 of 283 and 100 of 272. Mupen has SIG0 set in 323 of 323 and
321 of 321. Requiring identical RI snapshots keeps 52 of 139 and
48 of 131 ares early assertions, and 162 of 162 and 160 of 160 Mupen
early assertions. Neither native packet reproduces the BUSY and
old local word witness. These compare public readback at phase-matched
apertures and leave internal RSP instruction timing open.

| Packet | SHA-256 |
| --- | --- |
| SC64 A | `32a9b764dc1d8207f6bfbf2f8e69fdca8d138faf67e0d26b75031978e7678dff` |
| SC64 B | `ba385e8c91843172f1ebb062e7323cf0158b4b78c9246264102e788057a38bc7` |
| DSV5 control | `85165afbb396e78ee5b434b0175979bb604d4d97625de8522a539e93161a5d74` |
| ares | `7c5820e8c5eda3d0d16dec24270aef7c143665ce9eb795ff7a5396dd60b737e0` |
| Mupen64Plus | `cb4ff33a092952113806eaaf2742c547c1d782a9efcf298dbc611d43ebfc3e76` |

The qualification archive is
`Accu64Validation/runs/4e23546d0d248d47c7ae06d3ca04b874a57ad4cbc963027505329c3e5647fd79`.
It retains the request revision
`b8f2c6489bacaf62b31bef35e9332748e2324f6156c87aa1e80c078d75d96644`,
the two cold packets, the DSV5 holdout, and signed Count comparisons and
pinned native reference identities.

## Count labels and mapped command publication

DSC1 completed all 1,428 visits on each of three direct NTSC
SummerCart64 cold boots with Expansion Pak. Each boot used a
different rotation of the three Count seeds over the same visit
order. The Count write and START, END and observation instructions
stayed at the same cached PCs. The stored replacement color appeared
in 69, 70 and 74 of the 696 store visits. The latest replacement
was at extra CPU slot 15 on boot A and slot 18 on boots B and C.
The one-SW bracket spans 1–2 Count. The separate CURRENT read
takes 12–19 Count, with its earliest END observation at slot 42,
40 and 40 respectively. At slots 72 and 96 every store retains
the original color and every CURRENT observer sees END. These
stable late controls are scored. Earlier color and cursor data
remain raw.

Comparing store visits below slot 20 with the same seed and with
identical recorded beam and relative Count brackets and the same
reported RI bank, the color differs in 38/130, 31/60 and 48/120
pairs across boots A/B, A/C and B/C. Holding chronological visit
order instead gives 29/216 differences on A/C. The other two
ordered pairs have no comparisons with all those observations
equal. No chronological three-boot match meets those conditions.
The VI edge bracket is eight Count wide. The remaining variation
at a fixed seed leaves the exact physical CPU/RCP phase unresolved.
The raw data retain both edges of each interval.

Selected ares has no functional or late timing misses. Selected
and staged manual-current Mupen both pass the functional checks
and miss all 24 late store controls, returning the replacement.
The same selected Mupen with its mapped-epoch option passes the
late controls. With intersecting measured apertures, the ares
CURRENT read span differs from hardware by −5 to +1 Count and
Mupen by −18 to −10 Count. The passive Mupen traces reproduce each
corresponding guest packet byte for byte. With relative store issue
and source fetch clocks fixed, there are zero seed-associated color
changes in 181 default pairs and 526 mapped-epoch pairs. Testing only
the residue change in the existing native deadline expression flips
no colors in either trace. DSC1 therefore leaves the separate DSV3
boot-induced residue sensitivity open.

Linked DSV3 and DSV4 passed 1,816 and 1,808 visits. DSV3 retains 24
matched joint-new/solo-old tags per placement and the late CURRENT
split. DSV4 agrees in all 1,056 matched observations per historical
boot. The earlier installed CPU and RSP images keep both bytes and
link addresses.

Scope ROMs for seed rotations 0, 1 and 2 have SHA-256
`4618344466b0fd36fe6b9b99374b23634575c714cc510a0c44663a2e7be849fd`,
`83e0ed5b664e8d18a07a4eeaa11c4a2945576c27ac086fadfc2f83c2578b84c5`
and `f687b40380ebe616c928d2b41f01f3443a1d33e8eb73b0465ab146a7df089e87`.
The selected native lock is
`914c6fee1a05b119785828244c56e5dc981df4c5fe789728434d494fb7c4317a`.

## Short SP DMA eligibility

DSV5 completed 1,200 visits on each of two independent direct cold
NTSC SummerCart64 boots with an Expansion Pak. The scoped ROM is
`d72f141f59fdd8c6eaf51b49ad36664412800e1cc7ebd162248cb145455755f1`.
The integrated ROM is
`34c902c7d7dbaec783cac22fcf2af3c58bf345c3502109ca4098e354513e5a83`.
Both use libdragon `e356bf3f56f7` and code revision `81b7eb96`. The
packet SHA-256 values are
`26a718eea2cbfa11eb43595560183d3277f8ceacbbcdad490d370145e3528f26`
and `b8f05b50208bf8f2838b3418fcb84ee69e30d214996ca5e783292608d8971f91`.

The read handoff revision at intake was
`34067516a66eb253c44a5afb7a50dfbbca11abd3b9ad3cff9cb300b091665e4c`.
The revision used for qualification, including the appended
single-issue native dispatch comparison, was
`8a9d2a59c9a9321f5e04793ac5f6ca65cf7a8a29a3ffa2f8d9d72c882b20f5c4`.

| Observable transition | DPC parked, Count from HALT release | DPC live, Count from HALT release |
| --- | ---: | ---: |
| Shallow terminal signal | +79…+100 | |
| Long terminal signal | +187…+205 | |
| First BUSY | +187…+205 | +169…+218 |
| Terminal SP_DRAM_ADDR | +189…+209 | +169…+218 |
| First new CPU DMEM word | +189…+224 | +169…+227 |
| BUSY clear after the offer | +203…+220 | +205…+225 |

These are envelopes of the closest overlapping-phase brackets.
HALT release is +6…+9 Count from the DSV4 epoch. Subtracting the
shallow signal from the long signal yields +87…+125 Count across
all matched cohorts. In the quiet arm, the signed first-BUSY minus
long-signal interval is −17…+17 Count. The live interval is
−35…+31 Count where the actual END brackets intersect. These
intervals include observer resolution and overlap zero.

For each cold boot, the RSP reads the old word in all 96 slot-13
visits and the new word in all 96 slot-25 visits. In 24 slot-13
visits per boot, the CPU status read sees BUSY between the local
load's before/after signals. Eight use live DPC and 16 use parked
DPC, and the later local return value is old in each. CPU DMEM
read brackets span 15…29 Count. SP_STATUS and SP_DRAM_ADDR
brackets span 12…15 Count. The published cursor and local data
retain separate clocks.

Each boot has 462 intersecting live/parked CPU tap pairs across
all observers. There are 12 and 11 pairs with live BUSY and
parked post-offer idle, plus eight pairs per boot with a live old
word and a parked new word in the CPU DMEM observer. The actual
END stamps constrain how closely these compare. The signed
publication and readiness intervals leave grant-order ties
unresolved. DSV4 retains the separate color and CURRENT witness.

The exact reference lock is
`df2222749f2de787993be80ca16539df2cab3b8ace1eb43829dfd2ab8dbe4f1a`.
Both reference engines complete all 1,200 visits. Ares executable
`e6ceef0173ba77f614a9d921dcbe70e90004210b6d3e7a879e17cee17ada6421`
passes the guest checks and sees 16/256 BUSY samples against
120/256 on each N64. It preserves the two RSP-local tag sets.
Mupen core
`cb140a938db126834e54cb57254d037d60f147cc1a4410b57fc6fd0e2061f352`
sees post-offer idle at all 256 CPU STATUS taps and a new word at
both local slots. The 1,200 cross-boot bracket intersections on
the console give 1,188 matching categorical observations.
Ares gives 833/1,018 and 842/1,032 matching intersecting visits.
Mupen gives 729/1,193 and 727/1,187. Per-visit signed deltas
and refresh bank equality remain in the archived comparison.

The exact fixture, ELF, console and native packets are archived in
`Accu64Validation/runs/34c902c7d7dbaec783cac22fcf2af3c58bf345c3502109ca4098e354513e5a83/`.

## CPU SP_DRAM_ADDR sample aperture

Both direct NTSC SummerCart64 cold boots completed all 1,648 DSA1
visits with an Expansion Pak and four neutral controllers. DSA1
extends the qualified DSV5 branch at `13ab5842`. The original
CPU and RSP worker images and their linked addresses match the
qualified DSV5 ELF. Both boots report a HALT release bracket of
+6…+9 Count from the epoch and pre-launch RI_REFRESH values
`007e3634` or `007f3634`.

The two CPU instruction bodies give the same cursor classification
in all eight reciprocal visits per background, cut and boot.
The relative read apertures below include both the original
LW/SYNC and the LW with dependent XORI.

| Programmed cut | CPU aperture from HALT release | Parked DPC | Mapped DPC |
| --- | ---: | --- | --- |
| +196 | +190…+205 Count | prior | prior |
| +198 | +192…+209 Count | terminal | prior |
| +200 | +203…+218 Count | terminal | terminal |

At +198, the dependent body takes 14 Count with parked DPC and
12–13 Count with mapped DPC. The original body takes 13–14 and
12 Count respectively. The dry body takes 1–2 Count. The paired
dependent-minus-dry response adds +12…+13 Count parked and
+10…+12 Count mapped. At the mixed +198 cut, the later END
offer shifts by −2…+2 Count relative to the original tap and
+9…+13 relative to the dry tap. In separate +198 visits the parked
arm reports BUSY and a new local word through the CPU port. The
mapped arm reports pre-offer idle and the old local word. The
slot-13 RSP DMEM visits keep the old word and slot-25 visits the
new word on both boots.

The separate RSP DRAM_ADDR visits read the staged source in both
post-RD_LEN slots 1 and 2 and the terminal cursor by slot 7 in
both backgrounds. At slot 7 the complete RSP read marker brackets
span +187…+218 Count parked and +177…+228 mapped. The dry
markers overlap those intervals. The data constrain the local
cursor relative to RSP issue. They leave an absolute timing shift
and first grant at simultaneous eligibility open.

The preserved DSV5 selector on the same build completed all 1,200
visits. Its eight +198 parked/mapped pairs keep the same terminal/prior
split. The raw DSV5 SHA-256 is
`584068ed95922e1528769a4c768e8fe2e000493b9cb9eb76a97be1575bc8cc33`.

Both pinned native runs complete all 1,648 functional visits. At
+198 ares reads the staged source in both CPU cohorts and takes
11–12 Count. Mupen64Plus reads the terminal cursor in both and
takes 13–14 Count. In the independent RSP visits ares reads the
prior cursor at slot 1 and the source at slot 2. Mupen reads
terminal at both slots.

| Evidence | SHA-256 |
| --- | --- |
| DSA1 scope ROM | `daaaf9ce32249eba22eb443b86ab0206c6455e9df6ae6f5338629a6f0ed569dc` |
| Console A DSA1 | `5bb8b1969d5fe91bb8c2833d3413917e6ce2349f4a2583d43402b443f0c109d8` |
| Console B DSA1 | `b02c3af9505d924de8b727ea3390cdebd814242240b674ef9cd4be5df8d99d40` |
| ares DSA1 | `3048bc3cbb7e871cb3ccafabd456115740b7c858fd6211231def4c3b67a153c0` |
| Mupen64Plus DSA1 | `152bf956e59ace671bfd55393b3f60c772958e0de848d34eca50d8a6900a4294` |
| Native reference lock | `df2222749f2de787993be80ca16539df2cab3b8ace1eb43829dfd2ab8dbe4f1a` |
| Handoff at intake and qualification | `58b64ae474acf27d9f76714d989f2ef2cc2ad64ed463c3bfca6279b806d45114` |

The ROMs, ELF, raw mailboxes, native component receipts and signed
comparisons are archived under Default ROM SHA-256
`6f39081481e4ddb63f79537eb15150780d32b174a1c314a3a751193da5373ff5`
in the console validation archive.

## Independent command-data and CURRENT apertures

DSV4 completed 1,808 visits on each of two direct cold NTSC
SummerCart64 boots with Expansion Pak. The DPC START +200 writer
and cursor series retain the delay-36 RSP launch, both source
placements, and both reciprocal page assignments.

The adjacent Count closure is one Count earlier in 80 of 163
and 74 of 156 reads with the same observed issue Count, beam,
START, END, release, and refresh bank. All remaining matched
closures tie. The register-only control spans one Count. The
physical CURRENT read brackets with the adjacent closure span
11…14 Count. Grouping the read paths and solo/joint arms into
even-length blocks preserves their observed refresh-bank pairs.

All 416 phase-matched CURRENT states agree across the cold boots.
At planned +223, +224, +225, and +226, both read paths see START
with separate pages and END with a shared page in all four
reciprocal joint cohorts per boot. The earliest adjacent split
aperture is +227…238 Count. Solo DPC reaches END at the central
split controls with either placement. Same-bank adjacent edge
bounds span +224…239 for the shared page across cohorts and
+227…246 for the separate page. These are envelopes of the
individual transition brackets. The independent color/cursor
joins include both initial and replacement words in each joint
placement. Their conservative signed capture-to-cursor intervals
still span zero.

The writer-only visits pair 230 and 208 bare/SYNC stores or
shams at the same issue Count on the two boots. Every paired
color agrees. Both data words are selected within each command
placement. The late +220 programmed store retains the initial
word with either drain policy. The unrelated-page write shams
also retain it and pass their backing and neighbor guards.
SW endpoint variation and the independent CURRENT reads remain
raw in the comparison.

In eight joint marker visits per boot, actual END at +205…207
precedes a +212…224 CPU status bracket with SP BUSY still set.
In 16 late joint visits per boot, CPU SP_STATUS sees the
post-local marker, new DMEM tag and BUSY clear before the
actual +247…255 END bracket. The intermediate marker apertures
leave order unresolved. RSP-local tag, BUSY, DRAM_ADDR and END
are also retained independently. These are observed publication
and offer relations rather than a calibration of SP bus release.

The exact stopped-VI Mupen model leaves every sampled CURRENT
value the same as its option-off control. Both return END on
both placements at planned +224. Its raw color changes occur
at the late programmed store. The option-off packet is
byte-identical to both pinned Mupen control packets. The pinned
ares also misses the reciprocal CURRENT split. Native comparisons
keep intersecting device brackets separate from the subset that
also intersects beam and refresh configuration.

The linked DSV3 selector completed all 1,816 visits on the final
ROM. Its quiet page and local publication controls, all 24
matched joint-new/solo-old tags per placement, and the independent
+224 placement cursor split match the two historical captures.

Scope ROM SHA-256
`8d2b1a9765b04b5d22cf2b2d011a3ba456d6e38567d54541b82f345a07f09daa`.
Integrated ROM SHA-256
`5dbf2b78175ec02818ea658148e286d73d8f163b63f949519287b549335315cd`.

## SP-first handoff across a shared source page

DSV3 completed 1,816 visits per cold boot on a direct NTSC
SummerCart64 with Expansion Pak. The delay-36 fine sweep holds the
same RSP offer, local observer and CPU timing slots as DSV2.
The shared-page variant moves only the eight-byte SP source
relative to the fixed first command and surface audit.

At START +200, both boots reproduce 24 phase-matched joint-new
and DPC-only-old color decisions per placement. Actual END is
+205…207 Count. The three distinguishing store cohorts span
+212…214, +212…216 and +219…221 Count from the ready epoch. For
the later matched store at +222…226, both arms retain the initial
word. The effect survives when the SP and DPC sources are on the
same 2 KiB page. Both reciprocal placements preserve the tag
decision wherever their actual release, offer and store brackets
intersect. All 685 cross-boot matched command tags agree.

The separate-page quiet probe favors the SP page at +192 and
the DPC page throughout the +196…204 sweep. The +120/+276
marker controls retain the known opposite orders. At START +192
the joint local publication bracket is slots 33…41 with separate
pages and 25…33 on the shared page. At START +200 both layouts
give the same slot-17 old and slot-25 new result with DPC live
or parked. BUSY is clear and DRAM_ADDR terminal at 25.

At the separate +224 CPU CURRENT cut, the joint cursor is still
at START. On the shared page, it has reached END. DPC-only
reaches END in both layouts. The actual CURRENT read bracket
at the reciprocal comparison is +227…239 Count. The independent
color witness does not shift with that public cursor difference.
The slot-25 CPU/RSP clock bridge initializes both markers for
every visit. Its public BUSY-clear intervals overlap the command
capture bounds, so the exact SP bus release and first DPC read
remain unresolved.

The pinned ares and Mupen64Plus references reach END in both
layouts at that CURRENT cut. The exact archived ares posted-store
trial reproduces the quiet separate-page cells but selects the
initial command word in the distinguishing +200 joint visits
on both layouts. Its modeled DPC sample is 27–29 master ticks
after its SP source sample and 19–21 ticks before its SP local
commit in the matched misses. Those are native model timestamps.
The option-off packet remains byte-identical to the pinned ares
reference.

The linked DSV2 control completed all 1,816 visits and preserved
its quiet page and known-order observations. Two ordinal SP-only
source tags moved between the calibrated +202…204 and +204…206
store brackets in the +184 phase. Their data follows the
previously measured outcome at the realized bracket.

Scope ROM SHA-256
`4d9f675d0df201eea7aec4167f2af3305cf9f353778dcb45c967215e33261225`.
Integrated ROM SHA-256
`4d2fa22377e25e4364f03a06fe40f5e39e52c59d8a957ae0c8221391c6939a70`.

## Quiet SP/DPC readiness crossover

DSV2 completed all 1,816 visits on each of two direct SummerCart64
cold boots on NTSC with Expansion Pak. Both probe pages classified
all four reciprocal cohorts at each quiet gate on both boots. The
+120 control completed DPC before the first SP offer marker and
favored the SP page. The +276 control observed SP drained before
END and favored the DPC page.

| SP delay | Last SP-like START | Its actual END, Count | First DPC-like START | Its actual END, Count |
| --- | --- | --- | --- | --- |
| 34 | +184 | +188…192 | +188 | +193…195 |
| 36 | +192 | +198…200 | +196 | +200…202 |
| 38 | +196 | +200…202 | +200 | +205…207 |

At the +192 gate and delay 36, the joint SP/DPC load takes 18 Count
on the SP page and 21–22 on the DPC page. The adjacent +196 gate
reverses the comparison to 21–22 and 17–18. The separated-order
sign holds across both page assignments. The +192 status apertures
that intersect the quiet END bracket provide a post-offer upper
bound. The pre-offer probe in the same programmed gate shifts
actual END later. The quiet overlap remains unresolved by
nonoverlapping device brackets.

At delay 36 and START +192, both boots read the old DMEM word
at RSP slot 33 and the new word at 41. The SP-only brackets are
17 and 25. Across all eight matched cohorts the signed
publication-slot difference is bounded by +8…24 slots. Independent
joint DMA_BUSY cuts see busy at 25 and 33 and idle at 41. Public
DRAM_ADDR is terminal at all three of those cuts. The local slots
measure visible destination progress and the public register
state separately.

All 187 cross-boot matched command tags and all 94 matched
source-store tag decisions agree. At delay 36 and START +192,
12 matched source-store pairs per boot select the replacement in
the live DPC visit and the initial word in the SP-only visit.
Their shared store-plus-SYNC apertures are within +204…213 Count
with live END at +198…200. At START +200, 24 matched command-store
pairs per boot select the replacement with SP DMA and the initial
word in the DPC-only visit. Their common stores are within +212…221
with END at +205…207. The tags show reciprocal changes in data
selection at intersecting apertures. They leave the separate
posted-store visibility clock and exact RDRAM grant time unresolved.

The pinned ares reference changes page sign at +180/+184,
+184/+188 and +192/+196 for delays 34/36/38. Mupen64Plus does
not resolve either page with its 1–2 Count quiet loads.
The byte-identical option-off packet anchors the exact ares
reservation build. Early command capture moves the crossover
to +196/+200 for delay 34 and extends the SP-like side through
+208 for delay 38. Both the early-sample and reserve arms
retain the early SP local publication at slot 17 in the +192
control, while both improve the command tag to 24 mismatches per
boot among 176–179 phase-matched native comparisons. The reserve
arm adds eight SP source-tag mismatches per boot relative to
the early-sample arm. These are diagnostic model results.

The original DSV1 selector on the linked ROM still passes all
1,104 visits, reproduces all 416 matched command-tag decisions
against both archived boots, and preserves the known-order
and central page witnesses. Scope ROM SHA-256
`5003c018bebf955348232d1b011da338730fa9cec382a1aeeb15964d6f448f46`.
Integrated ROM SHA-256
`a9ffec6b6c923ee566a0b2c39f4d3c5e012fc164ee279a478664206c76bc49c6`.

## First mapped command capture around DIP2

DSV1 completed 1,104 visits on each of two direct NTSC SummerCart64
cold boots with Expansion Pak and four neutral ports. The in-ROM
guards passed on both boots and both pinned native replays. The
tagged first qword selected the same color in all 416 matched
cross-boot visits. Parked, no-store, store-to-guard and after-drain
visits kept their expected audited values.

At the +192 START gate, the latest in-range replacement selection
on silicon had a store-plus-SYNC bracket of +191…193 Count and
an END bracket of +199…201. The first post-END stores opened at
+204…205 and closed at +206, with END at +198…200. Their audit
consistently returned the initial word. Both native engines instead
returned the replacement at that opening. The following counts
match actual release, START, END and store brackets by visit, page
assignment, color direction and programmed cut. Both native engines
have the same mismatch counts on each boot.

| START gate | Native mismatches with SP and DPC | Native mismatches with DPC only |
| --- | --- | --- |
| +176 | 8 / 48 | 8 / 48 |
| +192 | 64 / 112 | 64 / 112 |
| +208 | 16 / 48 | 16 / 48 |

The +192 mismatches have intersecting store-plus-SYNC brackets
within +204…216 Count. The DPC-only mismatch shows that the SP
DMA is unnecessary to reproduce this particular tag difference.
The independent +208 source-store visit at the +192 START gate
still transfers the replacement through SP on both consoles with
live DPC, and transfers the initial word with DPC parked. These
are separate visits. The exact cross-client grant order and the
peripheral visibility time of the CPU store remain unresolved.
The unchanged DIP2 selector completed all 1,368 visits on the new
layout. Its early +204 source-store visit at START +208 still
selects the replacement for actual stores at +206…208 and the
initial word for stores at +208…210, which accounts for the
visit-level variation across the historical captures. For the
appended mapped-incumbent control, the linked DIP2 slot-25 visits
record CURRENT `001D13F0` in all 12 cuts across the three START
gates, and STATUS `07A8` in all 12 independent cuts.

The store-free page comparison identifies both separated-order
controls on both consoles and both page assignments. At +120
DPC finishes before the pre-offer SP marker and the CPU probe
favors the SP page. At +276, the SP post-offer idle marker
precedes END and the CPU probe favors the DPC page. In the +192
overlap, silicon reads the SP page in 18 Count and the DPC page
in 21–22. The pinned ares run reverses the pair at 22/18 Count
and Mupen64Plus returns 1–2 on either page. The overlap page result
is reported separately from first-beat order.

Scope ROM SHA-256
`de9437be64f237eda1f531a9defd2a92c9c4b487a293866df0b8b2226d43727b`.
Native lock SHA-256
`c928ee46b206d549fa71272526d8d0465b2cdaa477851bcdb5f3b617e6e7ae26`.
The cold packets, native capsules, decoder and matched signed
apertures are archived under the integrated ROM SHA-256
`1a18fad12e650b28f3ae5c1f477870ba344aeab2cbb5687ff1ddd64d1b5d36cc`.

## SP offer crossover around the DIP1 DPC pair

DIP2 completed all 1,368 visits on each of two direct
SummerCart64 cold boots on an NTSC N64 with Expansion Pak and
four neutral ports. Both pinned native replays passed the
functional guards. The original 1,280-visit DIP1 selector was
also rerun on the linked image. The source pages, eight-byte
descriptor, RD_LEN PC, tag opcode and local observer indices
remain those of DIP1. The parked DPC stays at the drained
`001D1080` aperture without a timed CPU START or END write.

### Register and publication observations

Each cell has four reciprocal visits per boot. At slot 25
DRAM_ADDR reads terminal in all the delay-36 cells. At the same
local slots, the independent tag and DMA_BUSY reads give:

| Nominal CPU START gate | Parked DPC | Empty incumbent plus follower | Mapped incumbent plus follower |
| --- | --- | --- | --- |
| +176 | New, idle | New, idle | Old, busy |
| +192 | New, idle | Old, busy | Old, busy |
| +208 | New, idle | New, idle | Old, busy |

The neighboring delay-32 and delay-40 slot-25 tag controls are
new in all three backgrounds at START +192. At delay 36 and
START +192, slot 9 sees the old tag in every background.
Slot 33 sees a new tag with the parked and mapped cases
while the empty incumbent with a follower still reads old.
Independent mapped DPC reads at slot 25 in the three delay-36
START cells see old-range CURRENT `001D13F0` and status
`07A8` with both pending flags set.

The delay-36 CPU status marker brackets at nominal START +192
span +191…218 Count for parked and empty and +191…219 for
mapped. Those bounds overlap with the other START gates.
Cuts ordered before START can move actual END later. At
nominal START +192, the +172 marker read closes before
START, while the +188 read moves END to +210…212. The full
packet preserves the before-START and after-END strata and
all actual write and read apertures. A physical offer shift
among those cells remains unresolved within the marker bounds.

### Source capture with the explicit store

Each source cell has four visits per boot. A is the initial
first word and B its replacement. For programmed store +208,
the +176 and +192 gates have intersecting store apertures
within +212…214 Count. The empty incumbent switches from A to
B with the later follower offer. The mapped incumbent captures
B and the parked case A in both cells. Moving the empty-arm
END from the +176 to the +192 gate gives a signed +16…20
Count shift in those matched store pairs.

At the +208 gate, the earlier +206 store is ordered before
the CPU START and END pair. Its matched empty/mapped store
apertures are within +208…210 Count and give A/B on both
boots. The +208 programmed store is ordered after END.
It opens later and gives A/A. The +192 gate's +212 stores
give B/A in empty/mapped order. The raw signed timestamps
preserve this reversal. All neighboring-word sham transfers
retain A. These comparisons establish source selection under
the store stimulus, with exact read grant and posted-store
visibility times unresolved.

Both replays under reference lock
`c57f545657944c2291f492d3d692e0a0476760045fcc6605db6aeb10fc2dc863`
return a new tag in the empty and mapped delay-36 slot-25
cells. The default Mupen64Plus parked delay-36 marker samples
already have SIG1 by +190 Count. The physical parked brackets
open at +191 or +192. The ares marker brackets overlap
physical at the affected delay. The separately supplied
opt-in Mupen redirect trial on DIP1 remains context for the
clock difference and has its own pins in the handoff.

The scored ROM SHA-256 is
`b9fd43d76cb680e01ef7ff8921745a1d425ee63e912a3393bbe7203916d607a7`.
The DIP2 selector SHA-256 is
`f6dd820f2759d28a22e827f44456a4c509d1cd9695017a9c462edb1b5c6dba1b`.
The archive is keyed by the scored ROM hash. The appended
redirect evidence was read before qualification at handoff
SHA-256 `4d56851176ef3bdfe13c4e0fbefd959a53bdd13d5adc8a1ff3e03810e7e02a56`.
[Fixture and decoder](../contention.md#sp-offer-crossover-around-the-dip1-dpc-pair)

## Short SP publication behind mapped DPC

DIP1 completed 1,280 visits on each of two independent
SummerCart64 direct cold boots of an NTSC N64 with Expansion Pak.
The two pinned native replays completed all 1,280 functional
visits. The original linked INC1 scope remains an independent
984-visit control. The 8-byte SP DMA uses the same RD_LEN PC
(`01B4`) and reciprocal sources as INC1. The quiet KSEG1 demand
and its companion instructions are byte-identical at the original
installed address. Refresh stays enabled, and VI is aligned at
halfline 192 with an empty window and then stopped.

### Register and data cuts

For RSP delay 36 and CPU START gate +192, all eight reciprocal
physical slot-25 comparisons show a terminal SP_DRAM_ADDR with
local BUSY still high and the destination tag still old. The
three values come from independent visits at that same local
slot. In the incumbent visits the matched DPC CURRENT is
`001D13F0`, STATUS is `07A8` and END echoes the follower's
end address. The old mapped range still holds CURRENT despite
the END echo. At slot 29 some live tags are new while their
empty-arm tags are old. The slot-31 comparisons also vary.
By slot 33 all sixteen individual tag samples across the two
boots are new.

The delay sweep also supplies unambiguous DPC controls. At
delay 24, slot 9, the live arm reads the old END and CURRENT
`001D1330`. At delay 44, slot 9, the live arm has moved
CURRENT to the follower START and both pending latches are clear.
CPU END write brackets stay in the packet. The separate
quiet page probes have four both-pending matches per boot at
delay 36 and gate +192, all with SP-page minus DPC-page
duration +4 Count and a calibrated DPC-page signature.

For the independently timed CPU visits at gate +168, the
status signals bound RD_LEN to +204…224 Count from the CPU
epoch. At programmed cut +224, all paired CPU STATUS samples
have intersecting bounds within +226…239 Count. The empty
arm reads `03C0` and the live arm reads `03C4`. Companion
read visits show terminal DRAM_ADDR and new CPU-visible DMEM
in both arms, with old-range live CURRENT still at
`001D13F0` and DPC STATUS `07A8`. A direct CPU DMEM read
may wait for the local port. These register and data apertures
preserve their observation uncertainty.

### Source-word crossover

The first SP qword starts with word A. The CPU offers word B
with an uncached store at a fixed PC, then SYNC, independently
of the local and CPU data observations above. The second word,
guards, final cursor and IRQs are checked. Each matched row
below has four reciprocal pairs per boot.

| Programmed CPU write age | Common actual Count bounds | Empty / live captured word |
| --- | --- | --- |
| +184, +204, +206 | retained individually | B / B |
| +208 | +211…213 | A / B |
| +210 | +214…215 | A / B |
| +212 | +214…218 | A / B |
| +216, +288 | retained individually | A / A |

All 32 neighboring-word store pairs per boot retain A in both
arms. The common split occurs with equal recorded RI_REFRESH
words within each pair. The incumbent changes which source word
SP captures under this store stimulus. Its exact read grant and
the CPU store's RDRAM visibility remain unobserved.

Under reference lock
`1763aed05512d4858b33628266a89904aed678802e632e3bb71f91a371c39f06`,
ares returns B/B at the +208 source write and A/A at +210 and
+212. Mupen64Plus returns A/A throughout the write sweep.
The physical A/B comparisons intersect both native store
apertures. At local slot 25, both native stacks already return
the new tag. The packets retain raw flags, cursor, beam and
Count values so these differences can be compared separately.

The scored ROM SHA-256 is
`4846e756d3c75c2ee9f150026d734912d6629b87c2463eff5fc543c3df1c2c56`.
The DIP1 selector SHA-256 is
`f2373c1b09ce70201820ce809cff003251bf0b47a273b7e06da8e779609a2e73`.
The qualification archive is keyed by the scored ROM hash.
The handoff revision checked at intake and before qualification is
`9a276a9b94b0c57ddb03d6edc6f995c46424eb99814584dd19acbbfe98602bf8`.
[Fixture and decoder](../contention.md#short-sp-publication-behind-mapped-dpc)

## RDRAM incumbent and follower readiness

The INC1 scope completed all 984 visits on each of two independent
direct SummerCart64 cold boots of an NTSC N64 with an Expansion Pak.
The two RHG1 bridge boots completed 144 visits each. The earlier
576-visit late calibration also passed on the same linked build.
The scopes use libdragon `e356bf3f56f7`, neutral four-port input and
an isolated EEPROM seed. Each visit reaches halfline 192 with an
empty vertical window, stops VI and retains enabled RI refresh.
The bridge and archived late controls give all 16 signed reciprocal
matches at the scheduled +340 Count demand. The established CPU
probe and RSP offer instruction placement are preserved.

The signed duration is the CPU LW on the SP follower page minus the
LW on the DPC follower page, from reciprocal visits. The both-pending
witnesses use separate matched RSP observations. The mapped DPC witness
requires the old range still active, START and END pending, and a
busy SP read with its destination tag still old.

| Incumbent | Both-pending taps per boot | Calibrated DPC-page pairs A / B | Signed Count in matched pending pairs |
| --- | ---: | ---: | ---: |
| 2 KiB SP on the SP follower page | 13 | 11 / 10 | +3…+5 |
| 2 KiB SP on the DPC follower page | 12 | 11 / 12 | +3…+5 |
| 2 KiB SP on a third page | 16 | 13 / 12 | +3…+5 |
| 896-byte mapped DPC range | 19 | 7 / 7 | +3…+4 |

Each SP placement has four matched both-pending pairs per boot with
DPC END visible before the RSP's follower offer. Their signed cost
is +3…+4 Count. With the incumbent omitted, four DPC-ahead pairs
are −4 Count and four SP-ahead pairs are +4 Count on each boot.
The SP-only tail cuts observe 44 old and 28 new tail values per boot.

The resolved post-settlement signatures are compatible with the DPC
follower being serviced last even when its END was visible first.
The mapped DPC predecessor produces the same signature in the sampled
near-boundary cohorts. Its readiness labels remain near or unresolved,
so it supplies no exact ready-order reversal across incumbent types.
Other apertures retain raw timings without a grant classification.
Across the resolved SP-incumbent pairs, the first-positive SP marker
minus first-positive DPC terminal observation is −33…+17 Count.
For the mapped DPC incumbent it is −65…−33 on boot A and
−65…+17 on boot B. The full observation intervals remain separate
from the inferred page signature.

In the pinned replays both engines pass the 984 functional visits.
Ares gives −4 Count throughout, while Mupen64Plus gives −1…+1 Count
and no tagged both-pending aperture. Native and physical comparisons
retain the actual offer, cursor, Count, refresh and data fields.

The INC1 ROM SHA-256 is
`18536c66d2aea3830c9b09aaa8b395cc5ef74d11fdf80f4782085801d0dc2a37`.
The bridge ROM SHA-256 is
`f58d7c5cc74d5ae99b1876dd4bd884fdbf7aca9c496ceb4545f1f52d095ae13a`.
The qualification archive is keyed by integrated ROM SHA-256
`aedf6a8e874d506111cc9f4a128c1f9157f298546204b9c9566bead742564575`.
The archived handoff revision has SHA-256
`68cd9091c7ed413fdd6a79758340c381ef1e09f65998475fec0c808e614a9659`.
[Fixture and decoder](../contention.md#rdram-incumbent-and-follower-readiness)

## Paired CPU, SP and mapped DPC publication

The PGA1 cases ran on the NTSC N64 with Expansion Pak, direct
SummerCart64 boot, and four neutral ports. All video alignments
reached halfline 192. RI_REFRESH read enabled before and after the
apertures. The scope records offered addresses, raw Count bounds,
markers, cursors, IRQs and data independently. The signed counts
from fixed observation slots are retained with ambiguous apertures.

Both cold boots of each original pair passed all 1,416 visits.
The CPU/SP ROM is
`60465c2ff5a5ac5c604d280d7cf767268f42565cb9e002cf12a6742473a4d9be`.
The DPC/SP ROM is
`d1ee1c3f4fc62e406950c1a8ee126ebb1aeb4134e0ba2ad31a9feba45fda05a5`.
Of quiet CPU pairs with intersecting issue brackets, the
joint-minus-solo dependent LW duration ranges from −1 to +9 Count.
On each boot, six local samples see an SP tag before the CPU issue
marker. Twelve show CPU consumption with the SP marker still clear
and an old tag on the corresponding SP sample. These are separate
raw observations of the CPU response and the external marker path.

For each boot of the DPC/SP pair, three observations see DPC CURRENT
advance before the SP tag changes. Twenty-three see a new SP word
followed by unchanged CURRENT and an accepted END. Another twelve
see the SP tag and unchanged CURRENT with END still empty. The other
178 paired local-first observations have inconclusive publication
order. These counts concern visible data and cursor events.

The 1 KiB and 2 KiB owner crossovers use a common older-source address
`001D0800`, a common queued SP source, and the same peer address within
each placement. Each of their two independent boots passed all 1,212
visits. The table counts the DPC joint owner-tap rows that have a FULL
SP queue, an old last word in the owner transfer, accepted DPC END and
CURRENT at START. Each column has 126 eligible rows per capture.

| DPC owner crossover | 1 KiB owner | 2 KiB owner |
| --- | ---: | ---: |
| Console A | 81 | 108 |
| Console B | 81 | 108 |
| Pinned ares | 1 | 51 |
| Pinned Mupen64Plus | 0 | 0 |

In the reverse-ready extension, a separate early RSP cut sees the
2 KiB owner active and the SP request queued with DPC END still empty.
Later fresh launches at intersecting actual DPC issue brackets show
DPC END accepted and CURRENT unchanged while the oldest last word is
still old. The +28 Count target crosses the SP offer window in the
opposite direction from the early DPC offers. Those observations
bound the overlap while preserving the uncertainty between a grant
and its public data or cursor effect. ROM
`3c2fa5f0e217f79c2ab77d7949068da1b0ba1c1d4404cdcb8cfe66796099b8ba`
passed all 1,308 visits on each cold boot. In the 2 KiB early
arms, DPC END opens at +82…+84 Count after HALT release, before the
solo RSP offer markers bracketed at +91…+116. The later arms have
12 reverse-ready comparisons per boot with intersecting DPC issue
brackets at +130…+132 Count, covering all three physical placements.
The corresponding later intersections yield zero reverse pairs in
both pinned reference replays. The extended owner scope's
both-pending counts are 81/144 for 1 KiB and 120/144 for 2 KiB on each
boot, versus 1/144 and 50/144 on ares and zero on Mupen64Plus.

The cached-victim control uses the same aligned LW with the opposite
tag at the same index. The prototype required a distinct clean TagLo
state field. The retained captures' clean and dirty seeds both show
`0xc0` in those state bits. Actual backing shows `69784219` before
both apertures, and `69784219` or `3B39EA71` after the ordered load
for clean and dirty arms respectively. The guest grades the resident
tag addresses and old and ordered backing values. The raw state bits
and the earlier native probe packets remain available. Both cold
boots of `a8ff21e3fc0957e77e2b381604cf83615f48d15afd3bf65eb6104301b1ecdf6b`
passed all 600 visits. The 104 and 103 issue-intersecting pairs give
−1 to +1 Count dirty-minus-clean CPU duration across the two boots.
Both native replays passed the backed checks. The ordered backing
observation verifies eventual writeback independently of LW return.

The archived MSL1 and WIS2 captures remain independent placement and
sustained-rate controls. The later RI refresh scope can use the
separately learned BANK and REF_ROW phase and the enabled, bounded
pause and quiet-phase comparisons described in the handoff.

The visible CPU/SP and DPC/SP holdouts each passed 660 visits per
cold boot and in each pinned replay. They retain halfline 192 and the
same release-relative targets. The physical visible CPU/SP
joint-minus-solo LW spans are −23 to +12 Count in boot A and −4 to
+12 in boot B, for 121 and 119 pairs with intersecting issue bounds.
Blank and visible samples retain their own beam brackets and signed
comparison sets.

The original unparameterized #1507 passed its separate timing check
in a cold mailbox run on the final integrated build. Its packet
SHA-256 is `4632b8cac9c5ba7104e4ff17a80bfe3ac59fea8064052b95b85053f347894f99`.
The qualification archive is keyed by the final scored ROM SHA-256
`cbe2b99c0e8486658075e6e0052b0b824e647cddd8ec8f289bd1b59a972fb31e`.
[Fixture and decoder](../contention.md#paired-cpu-sp-and-mapped-dpc-publication)

## First-qword publication and RSP launch

The short PGA1 profile uses the same queued DMA source, mapped list
base and 2 KiB owner as the qualifying `0000002C` crossover. The
owner source is `001D0800`. The SP source and mapped list start are
`001D02C0` and `001D0100`, with one address moved to its `005Dxxxx`
counterpart in each remote placement. These are physical addresses.
The independently qualified older workload retains its own cartridge
and raw packets.

The short profile of the integrated build has SHA-256
`0dec9e24745e52397c6df0aa7b5c182174824b559d39109cfad288250416c4ab`.
The launch profile has SHA-256
`02e0de0859aa9981499bad42ccccd67a3d85601d5c8395700e0a6fd38a22cdba`.
The qualified SDK is libdragon `e356bf3f56f7`. The physical launch
conditions use an NTSC Expansion Pak console and direct SummerCart64
boot with four neutral controllers. RI refresh remains enabled
across the apertures. The `0000002C` CPU and RSP images are
byte-identical to the previously qualified images. The new CPU
and RSP images have no instruction relocations.

The short profile records separate Count bounds for HALT release,
the first END, each CPU observation, the later FullSync extension,
and raw MI.DP. RSP-local paired rows show which result was visible
when both public events could be ordered by the two samples. The
register-only Cause poll records the later RSP marker, with exact
instruction slots for the earlier local sample. The decoder
preserves one-sided intervals and missing positive Cause samples.

The physical short sweep identifies SP-tag-before-CURRENT publication
in 14 cuts per readiness direction on each cold boot. This occurs in
all three placements. Each boot has 42 tagged both-pending cuts.
Twelve of them also close the early DPC offer before the solo SP
offer bracket. Two late cuts have a matching early observation with
SP queued and DPC END empty. At intersecting apertures, reversing
readiness changes none of the 72 tagged pairs or their companion
CURRENT values per boot. Physical DPC CURRENT follows the SP's public
terminal cursor by a signed +4 to +44 Count interval across the
grouped one-read bounds. The narrowest SP and DPC Count brackets are
20 Count each. Independent RSP-local old/new samples narrow the
owner-tail and short-tag transitions to four programmed instruction
slots. The isolated CPU DMEM tap takes 15–79 Count, including early
visits that return stale data. That extra access stays separate from
the local publication observer.

The fixed entry's first signal is +7 to +21 Count from HALT release
with no owner, a 1 KiB owner and a 2 KiB owner on each boot. The
matching NOP runs reach BREAK at +280 to +294 Count without an
owner and +280 to +300 with either owner. The physical launch
brackets intersect across all three owner lengths. Mupen's
first Cause sample is already asserted in all 48 marker visits
and its 32 owner NOP visits retain open Cause brackets.

Both cold boots and both pinned engines complete all 1,248 short and
96 launch visits.
Neither gives a same-visit SP-tag-before-CURRENT observation in the
short profile. The pinned Mupen replay produces no qualifying
both-pending cuts. It has 600 short-profile visits without a positive
Cause read before the register-only park ends. The late raw MI and
settled payload remain available for those visits. The pin is
`c41580e0eafa100a13c771d528d757c5b93002bd6bfd1653af3171d251852791`.

The integrated `0000002C` holdout completed all 1,308 visits in a
separate cold capture. It reproduced 81/144 and 120/144 verified
both-pending cuts for the 1 KiB and 2 KiB owners. The corresponding
pinned replays show 1/144 and 50/144 in ares, and zero in Mupen.
The separate fixed release-phase holdout passed all 512 visits.

[First-qword fixture](../contention.md#first-qword-publication-behind-an-sp-owner)

## Command word visibility and SP owner completion

The PGA1 command audit uses a 2 KiB CPU-origin SP owner, an 8-byte
RSP-origin write to `001D0100`, and an independently offered
one-qword DPC read. The CPU sees settled backing and raw MI.DP after
the window. The deferred suffix paints the color selected by the
earlier command or the seeded color for NOP. An ignored NOP payload
has a third legal fill color if the header and payload are observed
from different qwords. The SP-only audit skips the rewritten word.
The DPC-only audit checks the initial one.

The command cartridge SHA-256 is
`0cd7b5a26cbfbe251b28423b83446c38db1d5f7aad5c6a753085638dee779110`.
The owner-only cartridge SHA-256 is
`8e28272d1e54c318830ca5bc990a96488e92294663813a334bab004ddd3f1602`.
The local-port cartridge SHA-256 is
`1c34502ab4467f0bbbae7ed559cdf8f88fab07ec7c250c23bd6df052246b043d`.
The captured software uses libdragon `e356bf3f56f7`, direct
SummerCart64 boot on an NTSC N64 with Expansion Pak, and four
neutral controller ports. RI refresh reads enabled before and after
the apertures. The saved read/read and launch instruction images
from the preceding qualification compare byte for byte.

On each cold boot, the command audit selected the written qword in
all 32 joint visits at each of the three END targets, with both
initial word orders. The actual opening brackets were +79 to +83, +127 to
+131 and +315 to +317 Count from release. The two close targets
included 16 and eight old-owner, SP-queued, DPC-pending witnesses.
The late target ran after the queued write. The solo audits and
the final backing checks passed in all 288 visits. A first launch
of this cartridge logged startup and timed out without a mailbox.
The independent retry completed. The timeout transcript remains
in the archive.

Pinned ares exposed the initial qword in all 64 close joint visits
and the written qword in all 32 late visits. Pinned Mupen exposed
the written qword in all 96 joint visits, with zero verified
both-pending cuts. The two pinned replays pass the payloads,
solo audits and final backing checks. This is a read/write command
state observation. The independent read/read first grant remains
open.

Each exact owner-only packet completed 92 visits. The qualified
CPU BUSY-clear brackets, measured from the RD_LEN store, fall within
+116 to +145 Count for 1 KiB and +232 to +253 for 2 KiB. The
RSP-local last-word transitions sit between programmed slots
152 and 160 for 1 KiB and between 304 and 312 for 2 KiB. The NOP
BREAK Cause brackets are +286 to +299 Count for both. Both
emulators complete all visits. Ares advances the local sample
threshold for both sizes. Mupen exposes the new word on every
local tap and projects the 2 KiB BUSY-clear bracket to +250 to
+271 Count. The owner path's first standard capture also stopped
after startup. Its successful exact-ROM recovery enabled USB
progress during the startup countdown. The other cold capture
used the ordinary launcher. Both retain the measured apertures.

The overlapping local-port arm reads `0BF8`, the owner's last
qword, while the disjoint control reads `0D00`. Both cold packets
return the old seed at age 168 in the disjoint arm and the
owner's word at the same age in the overlapping arm. Both
post-load STATUS taps show BUSY. At age 220 both arms see the
successor and the subsequent STATUS reads show idle. The CPU
loads take 79 Count at age 168, 35 to 36 at age 220 and 15 to 16
at age 262. Both cold packets and both pinned engines complete
all 156 local-port visits. RSP-local
visits in the overlapping arm see the owner's word at slots
184 and 188 and the successor at slot 192. The plain CPU and
post-load CPU visits retain individual Count intervals. Both
pinned engines return the successor and report idle after the
age-168 CPU read, including the overlap.

[Fixture and audit](../contention.md#command-word-visibility-and-sp-owner-completion)


## RVO1 two readers around PI publication

Both [#4130 reciprocal scopes](../contention.md#two-readers-around-one-pi-publication)
passed 986 visits on independent original NTSC Expansion Pak
direct SummerCart64 boots. All 90 compact visits match the
expanded observations, and ordinary stock dispatch took
85.245 ms. The #4036/09 holdout matches its 1,448 archived
checked visits. #2004 passes all 20 arms and 10,818 checks with
its original NOP window.

At PI opening +200 Count and SP release +1160 Count, DPC issue
clock 2731 yields DPC-old/SP-new. At the next CPU clock the
pair changes to SP-old/DPC-new. This result holds for both
palette roles and both list addresses. That cartridge scored
these eight visits in Default and both expanded orders. The other
close shared observations recorded the two legal versions for
diagnosis. Forty-eight of 476 matched one-clock comparisons reverse
a mixed sample order on both boots. The distinct PI-only
dependent reads bound the scout publication at +1166 to +1206
Count relative to the PI opening. These witnesses order the
samples while leaving private grants unresolved.

The production scorer rejects coherent swapped versions in all
eight graded adjacent visits per scope. The exact-ROM pinned
m263 Mupen replay completes all visits and misses the later
adjacent opening in four visits while retaining the wide
calibration. Its ROM verdict is the version mismatch, and its
sample pair differs in 400 of 680 shared close visits.

The addressed request SHA-256 is
`76988fe49bbd84ba86e5e6c0d1ce0331711c167978a2100e5032bc8c9abc3e12`.
Exact ROMs, raw packets, decoded phase comparisons and scorer
replay are in
`Accu64Validation/runs/rcp-two-reader-version-order-35a534df6e52-scoped/`.


### RVO1 phase-controlled version checks

The original-console follow-up used the #4130 cartridge displaying
revision `9e84d1332`, SHA-256
`56a09a574c068a63bf8038caab27beb51d6c06b8d3a12f39b299a29d916b977f`.
The exact request, ROMs, version pairs, brackets and replays are in
`Accu64Validation/runs/rcp-rvo1-phase-scoring-56a09a574c06-scoped/`.
The compact menu dispatch took 89.914 ms. It scores 40 shared pairs
within 106 visits. The two new adjacent controls keep PI at +208 or
+213 Count and move DPC by one CPU clock. Each changes one reader's
version and retains the other reader's version.

The expanded original-residue sweeps grade each of 680 shared
phase cuts in a 986-visit scope. The two traversal orders agree
at both command addresses and with both palettes. Starting the
primer and offers 63 Count later in the same refresh aperture
preserves all 680 results. The other two guarded Count residues
change 80 and 76 version pairs. Those residues retain the offer,
functional and guard checks and report their version pairs for
diagnosis. Equal versions leave the relative reader order unresolved.

The board used direct SummerCart64 boot on an original NTSC console
with Expansion Pak, an isolated EEPROM seed and a neutral receiver.
PI, SP and DPC openings retain the scheduled Count halves and
their three-Count enclosing brackets. The late BANK control's
last dependent read closed within 2,232 Count of the rising BANK
bracket. The primer and independent PI-only CPU values agree
across all three Count residues. VI crossed a field with an empty
window and stopped before measurement. AI and SI stayed idle.

The first failing warm #4036/09 and #4130 rows both retained
the matched cold offer brackets. Their flag words matched bytes
left at those offsets by their predecessor tests. The two visit
planners now initialize the whole row. The same warm order passes,
including #4036/09 and #2004. Compact dispatches in that sequence
took 89.566 and 77.339 ms. The cold #4036/09 and #2004 holdouts
also passed.

Replacing the captured colors with their coherent one-clock
neighbors rejects 16 substitutions in 16 newly scored compact
visits and 144 substitutions in 140 newly scored visits of the
stock forward scope. These replay verdicts preserve every launch
and functional guard and fail the ROM's version-word check.
The replay also changes PI age by one Count, substitutes either
equal version pair and transposes the mixed versions.

## RVP1 isolated and paired PI publication

The [#4131 fixture](../contention.md#pairwise-readers-around-pi-publication)
qualified on original NTSC hardware with Expansion Pak using direct
SummerCart64 cold boots. Default passed all 256 visits and its menu
dispatch took 135.105 ms. Both traversals passed 800 dense-grid,
1,088 isolated-age and 560 annulled-END visits each. The #4130/1
holdout passed with its original 986 version and CPU-word observations.

The standalone SP age split is new through PI +199 and old from +200
at all four tested DPC phases with END annulled. The empty-END arm
extends the new side through +200 at issue clock 2740. On the finer
+200 grid that difference appears at clocks 2738–2740. For DPC alone,
the last new PI ages at clocks 2731, 2732, 2737, and 2740 are +198,
+199, +201, and +203. At PI +200, adding SP moves DPC's one-clock
transition from 2733/2734 to 2731/2732. Adding DPC advances the SP
sample from old to new at clocks 2730 and 2731. At PI +213, only
the paired DPC sees the new version, at clock 2740 in this grid.
All PI-off arms see the initial command.

All four matched configurations retain equal normalized offer
brackets and half stamps across 144 dense-grid cohorts. The ROM
checks each retained version independently, including both PI-only
load taps. Production scorer replay rejects the opposite mixed
order at all eight +200 flanks in both Default and the dense grid.
The late m1050 DPC substitutions fail in all 20 expanded visits and
all 16 included in Default. Substituting the empty-END result in
the annulled-END visit fails 12 expanded and eight Default visits.

The pinned a264 and m263 builds complete the exact compact ROM with
the version-mismatch flag. At +200/2732 both retain SP-new/DPC-old.
These checks identify sampled versions around PI publication.
An equal pair gives no relative reader order, and the public Count
and retirement brackets leave internal grants unresolved.

## Command fetch during a 176-byte SP write

CWW1 (`RUN 1507 000000A0`) passed all 832 visits on each of two
direct SummerCart64 cold boots on the NTSC N64 with Expansion Pak.
The scope ROM SHA-256 is
`9dc8a78031e0e96438e062ef8c3ba0df2d396f3f2d8061700a7bb14c93d94bdb`.
The console packet SHA-256 values are
`3ef514c647009242cb3c31ca91669f14e9c4f3e65e7c3ca51235d74c6d57117a` and
`5ee93c7dc07a5cbac11b8cc293e32447ffb0925f5dc38aa6b00a10f7d70748c8`.
The archive under integrated ROM SHA-256
`680e334c729fd4f579e3823f50a9ac2bac142cc09b990b9f4db4f4b0ba5431cc`
retains both boots, the decoder and the signed native comparisons.

Each boot records 48 phase-matched quiet head/tail pairs. Both
commands consume the written qword in every pair. RSP-local visits
verify 80 states with both requests pending per boot. For the
first END aperture (+79 to +85 Count from release), the head
backing is written and the tail backing is still initial in all
eight matched cohorts at programmed probe age 226. The CPU
read brackets span +231 to +272 and +231 to +277 Count from
release, respectively. The matching CURRENT reads remain at
START (+231 to +245 Count). At programmed age 258 both backing
words have published and CURRENT still reads START. It first
reads START+8 at the age-274 probe (+279 to +293 Count).

The CPU DRAM and WR_LEN visitors already see +176 bytes and
`0xff8` at programmed age 242 while STATUS visitors still see
BUSY. The independent quiet RSP BUSY-clear marker reaches
Cause.IP2 at +273 to +289 Count for the first END aperture and
+276 to +292 for the second. Local CURRENT stays at START at
the sampled BUSY slots for both apertures. It also stays at
START in the first sampled idle slot and reaches START+8 in
the later idle slot. Separate CPU visits show split backing
visibility. The samples leave the precise relation of DPC fetch
to the last SP write and BUSY deassertion between cuts open.

Pinned ares consumes the initial command at the first three
quiet END ages and exposes 18 local samples with CURRENT at
START+8 while the writer is busy. Its quiet retirement marker
for the first END aperture differs by −35 to +3 Count after
pairing actual openings. Pinned Mupen consumes the written
commands but exposes neither a both-pending sample nor the
requested Cause retirement marker. Both native packets pass
the backing, color and interrupt-acknowledgement witnesses.

## Post-grant RDRAM page witness

The original control ROM SHA-256 is
`ebbc18f51ebdb85938000dbc9cc38fb6c2d0747b7bec758210e5be2c22ee8cad`.
Both direct SummerCart64 boots complete all 1,152 visits with NTSC
Expansion Pak, four neutral controllers, halfline 192, closed
scanout, and refresh enabled. At intersecting absolute and
terminal-relative ages, a probe to the last-served adjacent page
takes 3–4 fewer Count across both probe addresses and both
client assignments. The 4 MiB-separated pair has zero difference
for both known orders. The signed controls retain actual aperture
and settlement clocks, including unmatched windows.

The simultaneous-request ROM SHA-256 is
`65f25330fa24ccd08847782275e7b2f52a9a42118f00f3c946a5108b0c8d3753`.
It completes all 208 visits per cold boot. The independent RSP
taps identify both pending with the old owner tail still old in
eight DPC-ready-early and four SP-ready-early visits per boot.
Four earlier SP-ready-early cuts still see empty DPC END. The two
groups use both page assignments. The primary CPU read opens
after both terminal observations. It takes 18 Count to the DPC
page and 22 to the SP page in every primary visit of each physical
boot and each readiness direction. The timing signature follows
the client when their pages are swapped.

The later ordered control ROM SHA-256 is
`c51eb36e8443bb325655d7f076ae55322382b65391d7219c931d7cf8410ead1d`.
Both cold boots complete all 576 visits. Both known orders give
overlapping absolute and terminal-relative ranges for every
reciprocal cell at all four programmed ages. Against these
windows, the simultaneous scope identifies the DPC page in
117 of 192 primary visits on the first boot and 114 of 192 on
the second. Both readiness directions and page assignments
are represented. The other 75 and 78 primary visits remain
unresolved. Most unresolved probes open eight Count after the
terminal observation, just outside the matched calibration. The
classifier uses intersecting Count ranges and retains exact
observed age keys separately. This outcome is
consistent with the DPC page being accessed last in those
cohorts. Public MMIO observations bracket the aperture.

Both pinned emulators pass every functional visit. Ares gives 18
Count to the SP page and 22 to the DPC page in the simultaneous
scope. Its separate observer verifies a both-pending aperture
once. Its ordered calibration has zero adjacent-page contrast.
Mupen64Plus has no verified both-pending observations and no
ordered timing separation. The pinned component-lock SHA-256 is
`91dab745a178c7045911fc22837d7bf557de6003d7631707c8bcc23b51339b4e`.

[Fixture and decoder](../contention.md#post-grant-rdram-page-witness)

## Short default contention and audio checks

Independent cold boots of `main` at `58e0fea` and the rebased candidate
at `d672fa9` used libdragon `e356bf3f56f7`, the original NTSC N64 with an
Expansion Pak, direct SummerCart64 USB launch, and four neutral controller
responders. Each boot followed about 5.03 seconds powered off.

| ROM | SHA-256 | Rows | Exact matches | Timings in bounds | Observations | Expected fault | Skips | Complete USB report |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Main | `24031f9d19430e78aaed63a6e9a5302ba4e40023f7f00de647784d272ef58e7c` | 1,015 | 412 | 145 | 284 | 1 | 173 | 120.913 s |
| Candidate | `dd85f6fd7292807bd8680f035014af202f289a93aebadb382509dedd9bb32cb7` | 1,046 | 412 | 145 | 280 | 1 | 208 | 90.263 s |

Times start at power-on and include the startup countdown. All 31 new
default rows completed. The 35 replaced rows reported intentional
on-demand skips. All other verdicts matched by ID. Targeted USB runs
of #24, #524, #1431, and #421 also completed on the rebased ROM.

The #1431 fix keeps snapshots in registers across the closely spaced
scheduled writes. Before rebasing, two cold batches and five targeted
reruns matched. The five raw rerun packets contain 100 arm traces with
scheduled writes bracketed 3–8 Count after the targets, inside the
existing 96-Count window. The original full DAC and contention workloads
also completed through targeted USB selection.

During the comparison against the earlier main revision `bbd05e3`,
the first candidate boot reported port 2's reset-reply bitmap `0x2` in
#544. The same bitmap is recorded for the earlier baseline `d0a6d3a`
in the earlier graphics acceptance qualification.
The identical-ROM repeat matched all unrelated outcomes and passed three
explicit #544 reruns. Its archive retains the initial failure and the
passing comparison separately.

The validation archive under the rebased candidate hash retains both
ROMs, revision metadata, full USB transcripts, and the per-ID comparison
in `short-default-landing/`. OBS did not respond to the screenshot
preflight on the first rebase, and the existing screenshots remain.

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
[Fixture and decoder](../memory.md#serialized-domain-1-pi-dma-under-vi-scanout)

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

### Integrated PI launch phase

Rebasing the ROM grader onto `010f528` moved the clock epoch to
`8005EDD0`. It shared a D-cache index with the live fields near
`80260DD0` for visit 0 of the visible +2 arm. In two scoped replays,
its first WR_LEN bracket closed 150–151 Count after its target and
its lower DMA duration bound fell below the qualified 36,720 Count
minimum. Other visits to that arm and all other brackets passed.
The same arm on unchanged `010f528` closed 47–51 Count after its
target and passed with a duration bracket of 36,771–36,822 Count.
Both ROMs read the same cartridge page into the same RDRAM destination.

Holding the schedule in registers and storing witnesses after WR_LEN
reduced the write bracket to two Count. This also advanced the issue
phase. The same arm still fell below the band when the write closed
16–19 Count after its target.

With an explicit 24-Count delay, the visible +2 first-transfer brackets
closed 40–43 Count after their target. Across three scoped replays the
duration brackets for those nine visits lay within 36,777–36,814 Count.
All 162 scored brackets passed with the original bounds.
[Full-suite comparison](landing.md#rom-verdicts-and-timing-placement-on-current-main)

### Instruction-cache-stable raw PI IRQ poll

The PI callback dispatcher in the previously failing #1137 layout
used the same I-cache index as #1443's closing Count path. The
callback ran between transfers and evicted that line. On the next
transfer, the positive MI.PI sample incurred the refill before
the closing timestamp. Moving the Count read into a branch delay
slot still allowed a cold branch target to stretch the bracket.
In a matched layout, filling that target reduced all 162 observed
bracket widths from 39–58 to 17–18 Count.

Revision `d2a1604f` takes both Count reads and the MI.PI sample in
one aligned, assembler-checked cache line. The closing read
precedes the branch. With the new loop deliberately linked to the
callback dispatcher’s I-cache index, #1443 passed startup and three
scoped reruns. All 162 captured brackets were 17 Count wide and
met the existing limits. The same poll passed the default, phase,
audio, and cause profiles on the earlier build at `10d7983`.

The landing ROM, SHA-256
`9d2186b36c4148e5dbc8b18a68f4a5c72875c194776b11467693736ebd0bb5ac`,
was built on `3ea5000` using libdragon `e356bf3f56f7`. The original
NTSC N64 with an Expansion Pak used direct SummerCart64 USB,
four neutral controllers, and isolated 4 Kbit EEPROM. The cold
startup batch and warm `ALL` each completed 1,072 rows with 413
exact matches, 145 timings in bounds, 293 observations, one expected
fault, and 220 expected skips. Both
batches passed with zero failures and zero unexpected skips. The
archive under the tested ROM hash retains the landing USB reports
and both ROMs. The earlier archive under
`ad63ee805f6056a797768cb8b1b0b9ac4cb384a5a6e58afedff0af9e14103197`
retains the branch-placement controls and raw packets.

### Cache-independent VI launch epoch

The diagnostic-export changes on `665eb877` moved the SDK's
`__boot_consoletype` from `80065A8C` to `8006725C`. The PI line-wait
helper reads that global to calculate its timeout. Its new D-cache index,
`1250`, aliases the saved return address at `807F9258` in `settle_video`.
The compiler reloads that return address before the subsequent Count read.
The main stack and the PI measurement instruction addresses were unchanged.

Matched instrumented baseline and candidate ROMs recorded the interval
from the successful VI sample's branch delay slot to the epoch, plus the
stack position. After each run's first trial, all 105 baseline intervals
were 3 Count; the candidate's 105 intervals were 59–67 Count. The stack
position matched. This moved the DMA schedule relative to scanout even
though the saved issue brackets remained only two Count wide. Moving
the cartridge fixture, moving the epoch datum, retaining it across the
DMA, and prefilling the complete measurement code did not fix that delay.
A matched diagnostic control replaced only the conflicting load with its
known N64 value. All 35 subsequent warm intervals returned to 3 Count,
and every original timing bracket passed.

The final helper captures VI and Count in one assembler-checked 32-byte
I-cache line, before branching, storing the epoch or returning. Its timeout
and poll state stay in registers. Four scoped runs of ROM
`fe83b1644475a70a53bddd74fb50665e76b5784aaadfcd05514c6eb44abfa1d1`
passed all 216 original timing brackets, including a repeat after the phase,
audio and cause profiles. Those profiles completed 144, 96 and 192 trials
respectively with no failed checks. The previously failing visible +2
first-block brackets span 36,773–36,803 Count, and the visible +256
second-block brackets span 36,678–36,710 Count. No timing band or the
existing 24-Count launch delay changed.

[Integrated validation](landing.md#controller-access-and-optical-diagnostic-exports)

### Phase-matched PI publication at offset 192

ROM `1e05d0b90e93d38a5d95e4c6a451845292a36b5511445cc8339ce72470954ce3`
passed 144/144 functional arms on each of two independent cold direct
SummerCart64 boots. The console was NTSC with Expansion Pak and four
neutral ports. Both boots used a 5.030-second off interval. Every
planned within-boot comparison had overlapping actual issue-phase
brackets. The priming transfer led the matched +192 transfer by
95,061–95,163 Count. The device snapshots show zero AI_LEN and idle AI
in all tested arms.

These are the pooled +192 issue-to-raw MI.PI intervals from the no-read
sham, with processor delivery held.

| Launch halfline | Scanout | First transfer, Count | Prior transfer completed, Count |
| ---: | :--- | ---: | ---: |
| 208 | H_START zero | 36,541–36,657 | 36,527–36,613 |
| 208 | Visible | 36,644–36,724 | 36,642–36,757 |
| 288 | H_START zero | 36,542–36,644 | 36,536–36,631 |
| 288 | Visible | 36,623–36,753 | 36,628–36,755 |

The last-word tap observed the final value in 11 of 16 +192 visits
per boot. The other visits retain the last sentinel with no positive
sample in the aperture. In those 22 observed transitions, the
last-word-to-raw interval spans −62…+197 Count. No positive tap
stayed MI.PI-clear on the following read. The tap and sham each
preserve their actual raw brackets so read perturbation can be
estimated independently.

When delivery was enabled at issue, the +192 exception-entry Count
preceded the callback by 288–738 Count and callback preceded foreground
return by 159–238. Those measures include the vector observations
and SDK service. All original payload, final cursors, callback count,
ACK and guard checks passed in both the phase matrix and the version 1
control.

Scoped pinned ares and Mupen captures passed all 144 functional arms.
Ares was +12…+355 Count later than the console in all 32 matched
+192 no-read comparisons. Mupen's signed range was −207…+141 Count,
with 23 overlaps, five early and four late. Component identities,
native and physical ROMs, signed observer comparisons and the original
packets are in
`Accu64Validation/runs/1e05d0b90e93d38a5d95e4c6a451845292a36b5511445cc8339ce72470954ce3/`.

The original version 1 bands still accept all three archived
standalone captures. In each new full-ROM cold repeat, three
version 1 first-block +2 blank witnesses put their upper edge
4–17 Count outside the published band. Both of those archived startup repeats also
report a #398 difference.
[Fixture and decoder](../memory.md#phase-matched-4-kib-pi-publication-and-delivery)

### Offset-192 PI with a short predecessor and queued PCM

ROM `01fcd3f3420a11fdf35f5f11530c4403d94c4a4495c1bd9fcbbe667b3d8eef0b`
passed all 96 arms on each of two direct SummerCart64 NTSC cold
boots with Expansion Pak, four neutral controllers and 5.030 s
relay off. The leading and measured WR_LEN brackets were separated
by 38,184–38,295 Count. The measured launch apertures span +533…+651
Count after the observed edge at halfline 208 or 288. BUSY and FULL
were set at the queued checkpoints. AI_LEN went from
1,008 at the early checkpoint to 904 before the measured transfer
and 696–704 at the final checkpoint. The actual age since the
second PCM offer was 38,812–39,026 Count at the measured PI offer.

These signed intervals pool reciprocal visits with intersecting
PI openings. The raw column uses the masked no-read sham.

| Paired contrast | H_START | Issue to raw MI.PI, Count | Issue to normal pre-ACK entry, Count |
| --- | --- | ---: | ---: |
| Queued AI minus idle | Zero | −110…+177 | −25…+55 |
| Queued AI minus idle | Visible | −171…+154 | −33…+79 |
| Short pair minus isolated | Zero | −190…+105 | −48…+27 |
| Short pair minus isolated | Visible | −170…+124 | −99…+29 |
| Visible minus zero | | −38…+287 | +63…+176 |

The raw AI and short-history differences bracket zero in all
matched shams. Normal delivery has a positive visible-minus-zero
difference in all 32 matched pairs. At overlapping PI and PCM
ages, the queued short-history shams span −110…+90 Count with
H_START zero and −170…+122 visible. The raw data retain each
specific halfline, observer, age bracket, and AI_LEN.

The final-word tap observed a positive sample in 23/32 and 21/32
visits. Its publication-to-raw bracket spans −49…+199 Count.
Every positive tap overlaps its raw MI.PI bracket, and the following
MI read sees PI pending. The ordinary pre-ACK vector-to-callback interval is 801–937
Count and callback-to-foreground receipt is 238–367. These
include the fixture's observer and SDK service. Both buffers
pass payload, terminal cursor, last word and guards. Every
measured transfer produces one acknowledged completion.

Both scoped native targets under lock `a49d2fc7` pass all 96
functional arms. Mupen core `3385d37e` sees zero positive tap
visits. For the phase-matched normally delivered arms, native
minus N64 is +5…+95 Count with H_START zero and −115…−5 visible.
Pinned ares `cf2d580e` is +206…+292 and +77…+195 respectively.
Its tap sees 6/32 positives. All signed native residuals remain
available separately from the hardware timings.

The first cold boot also passes the 144-arm long-gap phase
mode and all 108 published version 1 transfer checks. On that
boot, the idle short-minus-long raw sham is −109…+99 Count with
H_START zero and −103…+186 visible at matched issue phases. Each
history uses its own priming destination and observation schedule.
Cold B matches all 1,015 default result IDs on unchanged main.
Cold A differs only in #1464's `BAD_REFERENCE` timing verdict.
An earlier main capture recorded the same #1464 signature.
Both contemporary default baseline boots and the additional
current-main cold boot and four targeted reruns pass #1464.
The PI topic remains separate pending resolution of the
default-suite timing difference.
Exact ROMs, console transcripts, raw packets, source patch,
component identities and matched comparisons are in
`Accu64Validation/runs/01fcd3f3420a11fdf35f5f11530c4403d94c4a4495c1bd9fcbbe667b3d8eef0b/`.
[Fixture and decoder](../memory.md#offset-192-pi-with-a-short-predecessor-and-queued-pcm)

### PI-only Cause.IP2 near the final word

ROM `4974a5bb04d0228c4131d686da7e5304ccae70d368329ccb19c98638cc103e51`
passed all 192 Cause arms on each of two independent NTSC N64 cold
boots with an Expansion Pak, direct SummerCart64 launch, four
neutral ports and 5.030 seconds powered off. The same ROM passed
the original 108 transfers and their published timing checks,
the 144-arm long-gap phase matrix and the 96-arm PCM matrix.

| Cause observer | Last-clear to first-set IP2, Count | Word or sham aperture, Count |
| --- | ---: | ---: |
| Register-only sham | 4–8 | 1–2 |
| One uncached final-word load | 7–31 | 17–34 |

Of 192 word visits, 109 returned the final word. Twenty-four word
apertures overlapped the observed IP2 bracket and all 24 returned
the final word. The packet keeps both brackets and the sampled
Cause before and after the read. MI and PI were checked outside
the aperture, and CPU delivery stayed disabled until the final
pending-state sample.

With AI idle, all 48 phase-matched no-word pairs have a positive
visible-minus-blank IP2 difference, spanning +67…+254 Count. The
queued equivalent is positive in 46/48 pairs and spans −76…+272.
The visible delay is therefore already measurable at IP2 with
CPU delivery held. The same-ROM ordinary pre-ACK control remains
separate. The matched tap-minus-sham contrasts contain both signs
and include the actual tap and PCM-age brackets.

The full cold and warm comparisons against unchanged `5fe8b58`
preserve all 1,047 result IDs. The exact-ROM repeat completes both
`ALL` runs and all three documented shuffles with zero unexpected
results. The first attempt completed cold and both warm batches,
then stopped after the #1285 save-window marker during its first
shuffle. The archive keeps that transcript and the earlier
occurrence of the same marker before the PI Cause change.
The completed comparison and raw Cause, PCM, phase and default
packets are retained under the measured ROM hash.
[Fixture and decoder](../memory.md#pi-only-causeip2-near-the-final-word)

### PI length and final-word timing

The #1443 cold mailbox selects the original phase, PCM and Cause
packets with parameters C0, C1 and C2. The offer code for these
profiles runs from a warmed scratch image. An initial C1 run
recorded a WR_LEN bracket at +706…+769 Count from the beam edge,
one Count past the existing upper gate. The archive retains that
run and the fixed-launch captures under their respective ROM hashes.
Both C1 boots pass all 96 arms with aggregate WR_LEN openings
within +526…+686 Count of the beam edge. Both C2 boots pass all
192 arms. The exact ROM SHA-256 values are
`b689642cacd3e8436697398f2d1b3337e76b82de3c918b5f2304444ca5a5d56f`
and
`fea6d71ce71831e6bbdf0f22fdbccd343aa3f8d428ad9362b9744071fba5bc52`.

C3 runs the version 5 PIG1 sweep. The measurements use original
NTSC N64 hardware with an Expansion Pak, direct SummerCart64
boot, four neutral ports, idle AI and PI-only IP2 with CPU IRQ
delivery held. The source starts at cartridge address `0x1006ba00`
or `0x1006bac0`. RDRAM destination `0x001c5a00` and VI origin
`0x001a0000` remain fixed. The offer is at PC `0x801c88f0`,
the Cause observer starts at `0x801c8b00` and the timing
stack starts at `0x801cb000`. Both H_START states use the
same beam gate at halfline 208 and retain RI reads outside the
observation window.

The two 648-visit surveys of ROM
`8f48ca4d20228f4b2f48ceb176ece29ef2213fd0c9350e3be67899de0e7df893`
set the fixed tap gates and the scored envelopes. The absolute
sham limits include every observed Count bracket plus 18 Count.
The signed intervals and last-word limits include a 24-Count
margin beyond the paired and publication brackets. Final
qualification uses two independent boots of fixed-gate ROM
`58bf6f766c866babe4f3977dc93ba7c6c28d99e8b98fe777f4b310306e59fe7b`.
All 648 visits pass on both boots. Actual WR_LEN brackets span
+524…+562 Count relative to the measured line edge. All 72
visible–blank and all 72 source-placement pairs intersect in
phase across the two boots.

| Phase-matched comparison | Signed Count |
| --- | ---: |
| 4,096 bytes, visible minus blank, aligned source | +108…+136 |
| 4,096 bytes, visible minus blank, source offset 192 | +31…+76 |
| 512 bytes, source offset 192 minus aligned, blank | +49…+68 |
| 2,560 minus 2,528 bytes, source offset 192, blank | +260…+298 |

Each boot returns the old word with Cause clear on 133 visits
and the final word with Cause already pending on 144. Eleven
reads per boot return the final word and straddle the observed
Cause transition. That aperture permits either ordering within
the read. The raw exports retain each Count bracket, full
Cause bits and the word for every visit.

Both native replay stacks complete the 648 functional visits
and miss the timing grade. At 4,096 bytes their visible and
blank Cause windows overlap. The exact native component receipts,
the two surveys and the two scored cold packets are retained
under the fixed-gate ROM hash.

The full length scope is opt-in. The measured interval from
first to last offer takes 21.63 seconds on each boot. Each visit
settles video over two fields, and a single-length cohort crosses both source
placements, both scanout states and reciprocal observations. The
existing Default #1443 and #1599 paths retain staged DMA and
small-transfer timing checks.
[Fixture and decoder](../memory.md#pi-cause-and-final-word-timing-by-transfer-length)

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

## Integrated memory and contention suite

The 546-row suite integrates the memory/combined-contention probes and fast
mode on top of `0fba356`, including the newer CPU, RSP and controller timing
checks. It uses the [pinned libdragon SDK](../development.md#build-locally). The full ROM has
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

### Modes and phase controls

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

### Evidence and checks

[Reference rows](../landing-reference.txt) preserve recovery, audio and all
153 memory/contention rows from the full cold, runtime-fast and runtime-full
batches. [Provenance](../landing-reference.json) records both ROM hashes,
source revision, full transcript/wire hashes, counts, expected exceptions,
command timings, optical packets and durable archive locations. The raw
captures and pinned ROMs are retained under the runbook's
`~/Library/Developer/Accu64Validation/runs/<ROM SHA-256>/` directory.
Earlier memory measurements remain in the separate
[pre-integration qualification](../memory-qualification.md).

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

![Integrated fast-start summary](../screenshots/console-fast-integrated.png)

## Command placement during the split SP writer

CWW2 (`RUN 1507 000000A4`) passes all 808 visits on each of
two cold direct SC64 boots, including the writer-off and known-before
controls. The same-key physical packets agree on all CURRENT, local
STATUS and command consumption witnesses. The originally qualified
CWW1 selector passes all 832 visits on the same linked ROM.

The two actual first-END envelopes are +79 to +85 and +127 to +133
CP0 Count after SP release. Each boot has 160 paired CPU CURRENT
comparisons and 192 ordered local comparisons between the overlap
case and disjoint placements. All have intersecting offer and observer
windows, the same beam stamps, and the same RI snapshots within the
physical pair.

| Observer | Programmed cut | Recorded bracket after release | Both boots, all writer-on placements |
| --- | ---: | ---: | --- |
| CPU CURRENT | +242 Count | +246 to +263 Count | START |
| CPU CURRENT | +258 Count | +264 to +278 Count | START |
| CPU CURRENT | +274 Count | +279 to +293 Count | START+8 |
| RSP CURRENT then STATUS | slot 164 | Marker +243 to +260 Count | START, BUSY |
| RSP CURRENT then STATUS | slot 188 | Marker +256 to +276 Count | START, BUSY |
| RSP CURRENT then STATUS | slot 204 | Marker +265 to +286 Count | START, idle |
| RSP CURRENT then STATUS | slot 216 | Marker +272 to +289 Count | START, idle |
| RSP CURRENT then STATUS | slot 272 | Marker +315 to +331 Count | START+8, idle |

The writer-off controls already see START+8 at the +258 CPU cut
and local slot 216. No writer-on local visit sees terminal CURRENT
followed by BUSY. The two disjoint placements retain their initial
command, and the overlapping quiet offer consumes the written
command. The marker brackets include the subsequent IP2 assertion and CPU
observation latency. The precise SP and DPC edges remain between
samples.

The locked ares reference gives 47 terminal-CURRENT-followed-by-BUSY
observations. The published address-only source trial relink reduces
that to 30, all in the disjoint placements. Waiting for any writer
reduces it to zero. In the intersecting CPU apertures at the
programmed +242 cut, the address-only trial still reaches START+8
for both disjoint placements. The any-writer trial remains at START
in all three placements. At +258 both trials reach START+8 in all
writer-on placements, ahead of the consoles. The recorded RI
snapshots differ between native and physical runs. Mupen completes
all visits and settled payload checks and misses the timed
local END and marker guards. The trial's option-off packet is
byte-identical to the locked ares reference.

The configured ROM SHA-256 is
`34ca07f67006ba4524b371b8d3a796444485ced75bf3e2c30d2cf02c559337a7`.
Addressed handoff revision
`37f9c915d53eebe006344da64543b898c6035493a260adadc190829e878b7114`.
[Scope and usage](../contention.md#command-placement-during-the-split-sp-writer)

## Empty DPC END at the SP cursor aperture

Two cold direct SummerCart64 boots on the original NTSC Expansion Pak
console completed all 832 DSE1 visits with no guard failures. The
dependent CPU cursor samples agree arm for arm. Each cell below has
eight reads per boot across reciprocal visits, swapped source pages and
shared or separate command placement.

| Programmed cut | Neither | Setup START | Early empty END | Both |
| --- | --- | --- | --- | --- |
| +196 | Prior | Prior | Prior | Prior |
| +198 | Terminal | Terminal | Prior | Prior |
| +200 | Terminal | Terminal | Source | Source |
| +252 | Terminal | Terminal | Terminal | Terminal |

At +198 the read opening was +192…195 Count after HALT release in
every treatment. Twenty of the 24 outcome-changing treatment pairs per
boot had intersections in both beam-to-release and release-to-read
opening brackets. Thirteen also had identical sampled RI words.
The read took 14 Count with early END disabled and 12–13 with it
enabled. Matched dry bodies took 1–2 Count. The common empty drain runs
after the read. The later nonempty START and END open 37–38 and
39–40 Count after the read closes in the dependent +198 visits.

The independent RSP samples report the source at slots 1 and 2 and the
terminal cursor at slot 7 in all four treatments. CPU STATUS captures
retain the corresponding marker cuts and dry slots. The measurement
places the treatment effect before the nonempty offer and leaves the
unobserved intervals between RSP samples open.

Both native stacks under lock
`28ae0cd8fd4240750d91d1d3b519066dff273ec62afcdc706732ae06f840c751`
passed the functional guards. At +198 selected ares reports source in
all treatments and selected Mupen64Plus reports terminal in all. The
CPU timing and cursor outcomes are retained for comparison.

| Artifact | SHA-256 |
| --- | --- |
| DSE1 scope ROM | `b00f8484a64077cee8358c026dd25e72b6eed66bdeaac0cce3cde3076fbd1b5c` |
| Console A | `f09698098b36c2070e799739eaf34283bb5cd8090043b9a6469f1f101c8eb2bd` |
| Console B | `c0c4137ef98710f2e6bce2b15ae0e0c7473f04683be0cb179cd544b6798263a0` |
| ares packet | `ae7a757e020c79d72145f08e1168321752950a38a7fa975655b44522a289314b` |
| Mupen64Plus packet | `4c4d3726f83b898231e2e54cf5fb0df12bcb5221cb9d3672ee91ae331819e53f` |
| Handoff used at intake and qualification | `f075230f4d7e71edbe4be34bad7013d5fa05be333770f52cbd8e30d7b5bae1aa` |

The qualification archive is
`Accu64Validation/runs/df74f265447738356e3cb5e80c47f3bf6b9422a8a255f99092b10b6de81ae26d/`.

[Fixture and decoder](../contention.md#empty-dpc-end-at-the-sp-cursor-aperture)

## DPC START address and START_VALID at the RSP launch edge

Two direct SummerCart64 cold boots on the original NTSC Expansion
Pak console completed all 720 DLA1 visits each. All endpoint,
clock, cursor, payload and interrupt guards passed. The trial
used handoff revision
`21cc4c003e2dd1a1adbf288a8fb3e4500eb4bbe7500dcd55b2ee65eb4611010f`
at intake and qualification.

The first pilot sampled gate 144 at slot 9 and still saw
`START_VALID` in the mapped incumbent. The qualified ROM keeps
the CPU launch and the RSP sample PC and moves only that control
to slot 233. Both boots then give the successor START, clear
START_VALID, and successor END in every slot-233 control.
At gate 218 both incumbents give the prior START, clear
START_VALID, and prior END.

Each boot has the same 150 matched triplets. A match requires
intersecting beam-to-release, beam-to-CPU-read, release-to-START
and release-to-END intervals with identical RI snapshots across
the independent START, STATUS, and END visits.

| Gates | Incumbent | START / START_VALID / END | Boot A | Boot B |
| --- | --- | --- | ---: | ---: |
| 144, settled | Both | New / clear / new | 9 | 9 |
| 182–183, slot 9 | Both | New / set / prior | 20 | 20 |
| 184–186, slot 9 | Empty | Prior / clear / prior | 15 | 15 |
| 184–186, slot 9 | Mapped | New / set / prior | 5 | 6 |
| 184–186, slot 9 | Mapped | Prior / set / prior | 3 | 2 |
| 184–186, slot 9 | Mapped | New / clear / prior | 4 | 3 |
| 184–186, slot 9 | Mapped | Prior / clear / prior | 2 | 3 |
| 187–194 and 218, slot 9 | Both | Prior / clear / prior | 92 | 92 |

At gates 182–183 the new address and set START_VALID accompany the
prior END in the intermediate latch samples. At gates 184–186
the mixed mapped cases share release-to-START bounds within
+179…183 Count and release-to-END bounds within +181…185 Count.
Four matched mapped keys change state across boots despite
intersecting launch brackets. The result leaves the order of the
START address and START_VALID publication unresolved at that edge.

At gate 190 both boots give prior START, clear START_VALID and
prior END in all 16 visit keys. On the same ROM the pinned ares
stack completes 720/720 and, at that gate, gives new START in
12 of 16 address visits and set START_VALID in 11 of 16 STATUS
visits. END remains prior in all 16 END visits. Two of the four
gate-190 cohorts with cross-engine aperture intersections and
the same RI word disagree with each boot. Mupen64Plus completes
720/720 with a prior START and END even in the delayed settled
control. It flags 32 endpoint visits and retains all raw observations.
The reference lock is
`28ae0cd8fd4240750d91d1d3b519066dff273ec62afcdc706732ae06f840c751`.

| Artifact | SHA-256 |
| --- | --- |
| DLA1 scope ROM | `5efaa7a272e1f19bb2dd9fc5397105db69882e27b062f0447c272c2592cccee9` |
| Common ELF | `536a6cb144ba00aa5c1298a4449cc34e3990b19e456eb86d392bdc0d1d2ec2f4` |
| Console A | `8645cd50e69203745e76cf63cb21c3044de7398893263d00120f9b3af0cfe829` |
| Console B | `20798198b3c43bbc8e8414a572e220c3c4770c4ca1cce79d82bb2db1e80eabb5` |
| ares packet | `f2743576d11d26e2119044f9fd3934ba19c0e30d3ac0336b2566d02f8c424f73` |
| Mupen64Plus packet | `3cb6f769ac47c421c35e516dd432e361324f64dfe979c45f8308c8f67eea7af8` |
| Linked DLX1 ROM | `82e8fe9cae888fea92772a7a9e32e8cc8e2c1a290857de90f2dcf89a514f01a9` |
| Linked DLX1 console packet | `5bc192a08916c92f7537e2c0970ee9c0813ef2f4dd4f30c00d780c5c85adeb3f` |
| Integrated DLA1 holdout ROM | `5ee5ce7b590152ccf38b5228c471138ecd752831d459e96a4f01f49fbf7e59dd` |
| Integrated DLA1 console packet | `dcce7dff116e0e96c42b8747bbd194949756557d10eb060e00669cd3f32ec0ba` |

The qualification archive is
`Accu64Validation/runs/4b0060a8879b0b2289acaab301c305f57bbb6ab79640f759f9767b0537a1d196/`.

[Fixture and decoder](../contention.md#dpc-start-address-and-start_valid-at-the-rsp-launch-edge)

## Empty DPC END to SP release spacing

Two independent direct SummerCart64 NTSC Expansion Pak cold boots
completed all 1,120 DSE2 visits each with no guard failures. The
before/after RI words were `007F3634/007E3634` on the first boot
and `007E3634/007F3634` on the second. Reciprocal visits exchange
SP source and DPC list placement between `1D02C0/1D0900` and
`1D0AC0/1D0100`. Scanout is stopped at the timed interval after
alignment to halfline 192.

The empty END, no-op DPC STATUS and unchanged zero VI_H_START
writes gave the same states at the principal cuts on both boots.
The table shows NOP → each MMIO write. Times in the second column
are the bounds from the write slot to HALT release in CP0 Count.

| NOPs after the slot's closing stamp | Write to release | SP_DRAM_ADDR at +198 | SP_STATUS at +198 | Cause.IP2 at +204 |
| --- | --- | --- | --- | --- |
| 0 | 0…4 | Terminal → prior | `01C4` → `0040` | Set → clear |
| 2 | 1…5 | Terminal → prior | `01C4` → `00CC` | Set → clear |
| 8 | 5…8 | Terminal → terminal | `01C4` → `01C4` | Set → set |
| 24 | 12…16 | Terminal → terminal | `01C4` → `01C4` | Set → set |
| 128 | 65…68 | Terminal → terminal | `01C4` → `01C4` | Set → set |

At the +198 programmed cut with zero or two NOPs, all six pairs
per spacing and boot intersect in beam-to-release and actual
release-to-opening brackets, with identical RI words. The actual
common SP read openings are within +193…195 Count. MMIO-minus-NOP
read durations are −2…−1 Count for both dependent SP registers
and −1…+1 for the register-only sham. At +200 and zero NOPs the
writes give the newly programmed source while NOP still gives
terminal. All treatments give terminal at +200 with two NOPs.

At programmed +204 all 12 short-spacing Cause contrasts per boot
have overlapping openings within +200…202 Count from release,
overlapping beam brackets and identical RI. The Cause body takes
two Count with every treatment. All 320 dry Cause visits per boot
read clear. The guarded nonempty END in the +204 short-spacing
visits opens within +284…289 Count from release, after the tap.

The independent pre-RD_LEN interrupt signature extends the effect
beyond a CPU SP-register read. Its presence after all three
writes supports a general MMIO effect in this aperture. The
signed empty-END-minus-NOP edge bounds from the adjacent negative
and positive Cause visits are −4…+9 Count across both boots, so
they leave the exact lag unresolved. The marker includes release
acceptance, RSP execution and interrupt publication, and the
measurement leaves their separate contributions open. No matched
sample changes state at 8, 24 or 128 NOPs.

On the same ROM, ares completed all 1,120 visits and passed the
guards. It gives source at +198 and IP2 set at +204 for all
treatments, with all dry Cause visits clear. Mupen64Plus completed
all visits and gives terminal at +198 and BROKE in all early
SP_STATUS visits. Its 320 positive dry Cause samples invalidate
the pre-DMA marker comparison. The matched write and NOP
samples agree in both native outputs. The exact component receipts are
under reference lock
`28ae0cd8fd4240750d91d1d3b519066dff273ec62afcdc706732ae06f840c751`.

| Artifact | SHA-256 |
| --- | --- |
| DSE2 scope ROM | `94a8670035adb794825c8613c583e8dd4bc612b54beb0188dd5ae4d03f1837bc` |
| Common ELF | `a5494f56144c0c576f464ba95ac5c71c8f7e954dc2cb18146feaa804c91b20a6` |
| Console A | `78db328b42934a4fe6530837966b95e0758f7792ca5a302878851ae24e4dd47b` |
| Console B | `b8f9ad9158aa69e02423bbd3a9cff2decb15ef2960b6830713730c92145a3856` |
| ares packet | `134ae47855ee8103a36dde290d29ca7cd2ac956503d1ae21afb5bbaef59d318c` |
| Mupen64Plus packet | `fb53e6e6d69edfda1d53bf8ceb4b60b4d428254d46b405a0dcb63e9a73b9c937` |
| Linked DSE1 ROM | `80dfce5b21de0fd6b4c142c4a2555aa88e755e2167e142c4e8496ad6e56e702c` |
| Linked DSE1 console packet | `bd6e7d9d2bc0fb5178f106af7fe29da929c9ae7f935d5ace82bc76d4fc670041` |

The qualification archive is
`Accu64Validation/runs/414d49f6626639882922f07b8bd92ff1f86816b93c1fc213cd71fc3c3d9079a3/`.

[Fixture and decoder](../contention.md#empty-dpc-end-to-sp-release-spacing)

## CPU DPC response before an incumbent launch

Two independent direct SummerCart64 cold boots on an NTSC N64 with an
Expansion Pak completed all 768 DLX1 visits with zero guard failures.
At delay 28 and gate 190, the INC1 SP-on-SP CURRENT read took 13 Count
and the dry slot took 1–2. The read shifted the launch epoch by +11…+12
Count when free-running and −2…0 when anchored. The reciprocal
SP-page-minus-DPC-page result stayed within +3…+5 Count across all four
treatments. The two settled probes opened 21–22 Count after the last
completion observation. The known-order calibration labels some pairs
DPC-last. First-grant order remains unresolved.

At the DIP1 visit-18 key, the local STATUS read returned `0x0a8` in
all four treatments on both boots. The END brackets intersected the
original +197…199 Count aperture. Across gates 190, 192 and 194, both
boots returned `0x0a8` with the empty incumbent and `0x1a8` with
the mapped incumbent. Each separate slot-9 DMEM read returned the old
tag. The local observations agreed between read and dry in all 192
pairs per boot, including 157 with intersecting beam-to-release
brackets.

Both pinned emulators completed all functional visits. At DIP gate
190, ares retained START_VALID in 24 of 32 STATUS observations with
intersecting owner, HALT-release, START, END and beam-to-release
brackets on each boot. Mupen64Plus matched the STATUS values and read
the new tag in all 96 independent DIP tag observations. The archived
DCR1 duration control verifies 26–27 CPU clocks for idle or drained
CURRENT and STATUS on both consoles, with four clocks in the dry body.

The rebuilt isolated ares response trial reproduces the archived INC1,
DIP1 and DCR1 trial packets byte for byte and matches all 240 DCR1
duration controls. In DLX1 it retains the +4 Count reciprocal page
contrast while the settled age moves to 56 Count in each treatment.
None of the four anchored read pairs fits the calibration. The nearby
DIP gate-190 STATUS mismatch remains in 24 of 32 matched visits on
each boot with the response option enabled.

| Artifact | SHA-256 |
| --- | --- |
| DLX1 scope ROM | `e8c71b786754c6e404386ef822ebfefa73ae9cc920baa2f763914d91324a4ba6` |
| Console A | `5d0cee82f85f020007ae9d1fe89bcee43534c3bd32a71d1d5bb6c1c36b6f75d8` |
| Console B | `d1f4994a4c6f9d16414d97e2fbb00b1948b4a3c9b1bbd56d04e53057e5ae1210` |
| ares packet | `c8b6fba6d31487ce00802dccc8f13a70777a5ba15aa8a114e2ab61087e938411` |
| Mupen64Plus packet | `1c356d68d9f532f6a64f18d54e4b57900561ad34a6b6643b96e5ed226d20221e` |
| Isolated ares response packet | `2ddee128d2e7ec8d4e64b56f31203c0c844462cbabced1b7d710d069efe4a41d` |
| Native lock | `28ae0cd8fd4240750d91d1d3b519066dff273ec62afcdc706732ae06f840c751` |
| Handoff | `3beb2df98db53ce0f1c8644e6c05d317c2537f877ffcf46e35bb12a0d8039391` |

The qualification archive is
`Accu64Validation/runs/655e35a3b761f51660267b8db7173fe33d201692f27267eefb2c8f548ab1c047/`.
[Fixture and decoder](../contention.md#cpu-dpc-response-before-an-incumbent-launch)

## Reciprocal mapped incumbent readiness

Both direct SC64 cold boots completed all 976 INC2 visits, including
the page swaps and early and late RSP taps. Among same-key comparisons
with intersecting offers on both boots, 15 show the SP offer ahead of
the DPC pending latch and 10 show the DPC ahead. Both CPU probes in each
of these pairs independently witness the pending work. The signed
SP-page-minus-DPC-page demand is +3 to +4 Count in both readiness
orders. The qualified RHG1 comparison identifies the DPC follower's
page as the last serviced page in those pairs. The raw observations
give public latch and retirement brackets for these requests.

The no-incumbent visits measure −4 to −3 Count with DPC ahead and
+3 to +5 with SP ahead. The new SP-incumbent schedule retains the
settled guards and controls at the later RSP delay. INC1 retains the
earlier SP-incumbent schedule with the queued follower. Both pinned
native replays pass the functional guards and have zero pairs with
both pending witnesses behind the mapped incumbent.

The scope ROM is
`21e994385ee1059e289213b1cc249ff007be88d0efeb846088014eb97eb1882a`.
Both raw console packets, the timing calibration references, the
phase comparisons and native receipts accompany the integrated ROM
`04f78cc9bfdb3fc02c740c8f0a08a2a2a8f99afea52ee0b8604c8713f9d687e1`.
[INC2 setup and decoder](../contention.md#reciprocal-readiness-at-the-last-mapped-incumbent-parcel)

## RPY1 RDRAM parcel yield and follower readiness

Both reciprocal direct SummerCart64 NTSC Expansion Pak boots passed
900/900 #4024 visits. The compact cold scope passed 12/12 visits and
the USB Default preflight completed in 131.165 ms. The unchanged INC2
selector on the candidate passed 976/976 visits. Its matched page
signature identifies the DPC page as last with either public offer
order. [RPY1 fixture and commands](../contention.md#rdram-parcel-yield-and-follower-readiness)

The empty-incumbent SP-page-minus-DPC-page contrast flips from
−4…−3 Count at programmed gate 194 to +3…+4 at gate 195. The actual
END brackets are +197…199 and +200…202 Count on the worker epoch.
Both sides of this narrow crossover have unresolved RSP-side
readiness. The 896-byte mapped incumbent gives +3…+5 Count in both
identified readiness orders across the matched reciprocal page probes.
The independent RHG1 controls identify the sign for each last page.

The 768- and 2,048-byte SP reads have the same initial 512 bytes.
At the early seam cut the last word below the seam is new with
BUSY and FULL set. The first word above it is new in the within-page
visits and old in the crossing visits. Both placements show the new
word at the later cut. This is an observed split in local publication
while the SP follower is queued and DPC has accepted its END.

The 768-byte geometry reaches the new SP follower tag and terminal
DPC CURRENT by the +175 Count marker in the later-END order.
For 2,048 bytes, both readiness orders still show the old SP follower
tag and the DPC follower's start cursor at the marker ending between
+265 and +270. By the next measured marker, ending at +295 Count,
both witnesses have advanced. At the preceding tail cut in the
SP-first readiness order, crossing visits still have the old
incumbent tail word while within-page visits have the new tail.
The long owner starts at +4…7 Count. The positive next-service
witnesses therefore put an upper bound of 291 Count from the
owner's offer opening to those publications in the observed
geometry. The precise internal grant times and maximum
nonpreemptible interval remain unresolved.

The outgoing 2,048-byte crossing incumbent advances its public
SP_DRAM_ADDR by 896, 1,152 and 1,408 bytes at the three selected
cuts, with the SP follower still queued. Outgoing follower visits
retain the separate DPC cursor and final backing tag. The independent
128-byte PI read shows its last word old at the +1,145…1,167 Count
CPU bracket, then new at +1,252…1,270. Early raw MI.PI is bracketed
within +1,190…1,208. The matched predecessor and elapsed-sham visits
have identical DPC cursor samples and −1…+1 Count in the dependent
CPU read. These are bounds on public publication. The PI data-grant
slot relative to the followers remains open.

The exact-ROM ares replay passes the ROM checks in both orders.
It differs at all 48 mapped-incumbent cursor samples per sweep.
Mupen captures the start of both sweeps and fails on the first
SP-incumbent terminal cursor. It leaves the incumbent's terminal
address visible after the tagged follower data and settled guards
pass. The raw packets preserve that early abort.

The scope ROM SHA-256 values are
`f6e2f54735f4637ed3ae3ba88090ca9d9bd75bd0ccea06011c472819c06c2940`
and `ae6a97437a10ebfe1cc53a90a8a5995b77728613b5784f22aa926dec5c59d240`.
The raw packets, phase-filtered pair tables, PI calibration and
exact native component identities are under
`Accu64Validation/runs/rdram-parcel-yield-and-incumbent-577ac78e6618-scoped/`.

## RSP retirement and SP interrupt publication

Two direct SummerCart64 NTSC Expansion Pak cold boots each pass
all 1,584 SIP1 visits. The RSP runs the same 240 dependent additions,
DMEM store and SIG0 marker before every software HALT and BREAK.
The IRQ-off controls preserve that work and keep both raw MI.SP and
Cause.IP2 clear. The IRQ arms pass independent MI and Cause ACK
checks. VI is stopped and the DMA engines and mapped DPC are idle.

| Observed edge, Count from HALT release | HALT with SET_INTR | BREAK with interrupt enabled |
| --- | ---: | ---: |
| DMEM work marker | +178…199 | +178…199 |
| SP_STATUS.HALT | +184…202 | +181…198 |
| Raw MI.SP | +187…199 | +185…197 |
| Cause.IP2 | +194…201 | +191…198 |

The signed Cause-minus-MI brackets are −5…+14 Count for software
HALT and −6…+12 for BREAK. Cause-minus-HALT spans −8…+16 and
−7…+16. Each report retains the release bracket, last negative
and first positive per reciprocal pass. The intervals allow
simultaneous publication as well as a nine-Count difference.

The successor store and stopped PC distinguish the two stop
instructions. Each boot has 784/792 software-HALT visitors that
write the successor and stop at `0x4DC`. The other eight stop at
`0x4D8` with an untouched successor. All eight occur at the
programmed +182 cut, across both IRQ settings and reciprocal
orders, during either DMEM observation. The matching STATUS,
MI, Cause and register-only visitors reach `0x4DC`. All 792 BREAK
visitors on each boot stop at `0x4D8` with the successor untouched.
The calibration pilot had treated that valid software-HALT store
as a guard violation. The qualified fixture checks its relation
to stopped PC and protects the next instruction with a separate
word guard.

Both pinned native stacks pass the settled guards. Ares' edge
brackets overlap the physical observations. Both engines always
retire the software-HALT successor. Mupen still reads the old
work word and sees clear HALT, MI.SP and IP2 at the last planned
+360 taps. Its settled work and interrupts are correct.

The scope ROM SHA-256 is
`9fee02fd809e198fd3e65c20ca97b2cc05e9a4cbb390357613b8ff6a7e7859be`.
[Fixture and decoder](../contention.md#rsp-retirement-and-sp-interrupt-publication).
The raw packets, component identities and signed intervals are
archived under integrated ROM SHA-256
`965a4fb427b1c22861e441168fe6d508e500f73c4027908c960c7a8a24604749`.
The legacy PSG1 and DSE2 scopes pass all 1,344 and 1,120 visits
respectively. The integrated cold Default and warm ALL batches
pass all 1,090 rows without verdict changes against main. The
strict #1157, #1158 and #1163 diagnostics pass in both batches.

## SP interrupt and Cause sampling phase

Both ROM-direct SummerCart64 NTSC Expansion Pak boots passed all 1,536
SCP1 isolated visits. The six-slot sweep keeps the SIP1 resident worker
and the stop PCs fixed. Each observation uses its own launch. The CPU
release store is at `0x8021608C` and MI, STATUS and Cause share the
observation PC `0x80216784`. The two Cause consumers are four bytes
apart and share the input PC.

| Edge from the release bracket, Count | Raw MI.SP | Adjacent Cause.IP2 | Spaced Cause.IP2 | SP_STATUS.HALT |
| --- | ---: | ---: | ---: | ---: |
| Software HALT with SET_INTR | +185 to +201 | +193 to +204 | +193 to +203 | +183 to +205 |
| Interrupt-enabled BREAK | +183 to +199 | +191 to +202 | +191 to +201 | +175 to +202 |

| Signed contrast, Count | Adjacent Cause minus MI | Spaced Cause minus MI | Adjacent minus spaced Cause |
| --- | ---: | ---: | ---: |
| Software HALT with SET_INTR | -8 to +18 | -8 to +18 | -9 to +9 |
| Interrupt-enabled BREAK | -6 to +19 | -8 to +18 | -8 to +9 |

Every listed phase-paired interval includes zero. Across both console
boots, all 1,536 Cause reads agreed with the bit their consumer used.
The hardware aperture was 2 to 3 Count for the adjacent consumer and
2 for the separated consumer. Raw MI used 7
to 8 Count. Aperture and signed bounds retain
independent visit and release uncertainty.

The held MI.VI control passes a third cold console capture. All 768
Cause reads see and consume the already pending IP2. The SP ACK leaves
it set, and the final VI ACK clears it. The first two calibration
layouts rejected a valid stopped-scanout transition because CURRENT
briefly retained line 2. The qualified scope samples after settling and
checks that CURRENT holds steady across a further 4,096 Count.
The sealed ares and Mupen controls also retain the held Cause bit through SP ACK.

With reference lock `685c007857ee43f8e539826181876ede534dab77f4b2ef212145285eef64dc7b`, sealed ares overlaps
96 of 96 physical Cause apertures. The selected Mupen clears
the settled functional guards and has no bounded timing edges through
the last sampled cuts in this scope. The independently rebuilt archived
Mupen trial uses lock `21e22a1eb228d5d17a8f0e47603c53686044d368e7e7db67a56e14110ef28dbe` and component manifest
`29352ca40d791b6a7f42faa30dd9ef1486b43b1af288b3dbcfcb6970e9c86f0d`. Adding its six-Count option changes Cause
overlap from 2/96 to 92/96. The two options
produce identical raw MI.SP and HALT brackets, including 48/48
overlapping raw MI brackets against the console. The remaining four
spaced-consumer brackets end one Count before their physical lower
limits. This comparison leaves a fixed hardware publication delay
unresolved.

The stopped ROM is `47212092d9eb07b1ae287e751c8345b2a13a0f72be5869aeecf004c308226ead`, the held-line ROM is
`e4620de03d4d03519ddf1db8aaffc8550767d1b9ccfbafdfd0d6a05e0cabf966`, and the independent SIP1 rerun is `c593dbbef4efb0c3bbb3aba332fab50b2d6d1d13aeef9610dbbc488c05c02963`.
SIP1 passes all 1,584 visits and retains the original linked workers.
The integrated ROM `8dc970097d2ba5e76e9241bc4c693d325409015ded4b2376a95ae9073d0d8e95` passes both 1,090-row Default
batches. The archive contains the raw captures, signed intervals,
validated source and emulator build identities.
[Scope and decoder](../contention.md#sp-interrupt-and-cause-sampling-phase)

## CPU SIG0 yield across inert task kinds

Two direct original-console cold boots of scoped ROM `1ea67e9339adf3aa5d6b1b785120f4860f713e51af995852681cd42d15004893`
pass all 600 visits each. The CPU HALT release opens at target
+15 Count on the anchored phase grid. At planned +64 the
original DMEM result remains present at 35–52 Count,
the CPU writes SET_SIG0 at 67–69 and the worker yields.
This holds in the idle and mapped-DPC arms for all three task
kinds. The original SIP1 scope and the full cold and warm
suites pass. USB and optical capture identity and payload agree.

The validation archive `runs/1ea67e9339adf3aa5d6b1b785120f4860f713e51af995852681cd42d15004893` retains the ROM, ELF,
two physical captures, signed comparisons, pinned native results
and addressed handoff SHA-256 `0c952da21374fdbb835135a94dce8bebaa82106b120c25ad9c63ef27d2c35b9f`.

## PIB1 PI staging boundary at fixed cartridge page count

Two independent NTSC SummerCart64 ROM-direct boots of
`3259fdbb7ffc1be0610b4cb3b62c7ed303c3f5bffa8d6ef204ac926dce092791`
pass all 304 visits. Their packet SHA-256 values are
`4db96e970bddbd2c2646718edeb1b022114f8b7ddd9cb4c947130e0c91a22535`
and
`b162d5425400769f6d8aa6f991b020194931b6ce37153e4929214efbb3186ead`.
Both use the same isolated EEPROM seed and verified four-port
neutral receiver, and remain off for at least 91 seconds.
[Scope and decoder](../memory.md#pib1-pi-staging-boundary-at-fixed-cartridge-page-count)

The generated asset begins at `0x10069240`. Each trio starts at
`0x10069400` or `0x100695c0`, so only the latter crosses the
configured boundary at `0x10069600`. The physical RDRAM destinations
are `0x1a6200` and `0x1a6208`. The 416-byte installed sampler at
`0x801ea000` issues WR_LEN at `0x801ea078`, taps a word at
`0x801ea0b4` and polls MI.PI at `0x801ea120`. All WR_LEN brackets
share +5 Count from their scheduled openings in both directions
and boots. The adjacent Count stamps retain the within-Count phase.
VI is stopped and the RI endpoints retain refresh enable. The two
boots differ in their initial recorded RI bank bit.

Raw MI.PI brackets below are in Count from WR_LEN. Both reciprocal
orders verify the raw status, cursors, data, guards and ACK.

| Cartridge pages | Destination | 120 bytes | 128 bytes | 136 bytes |
| --- | --- | ---: | ---: | ---: |
| One | aligned | 1,116–1,135 | 1,184–1,203 | 1,262–1,282 |
| One | +8 | 1,116–1,135 | 1,184–1,204 | 1,263–1,282 |
| Two | aligned | 1,175–1,194 | 1,243–1,263 | 1,321–1,341 |
| Two | +8 | 1,174–1,194 | 1,243–1,262 | 1,321–1,341 |

The phase-matched increments are +49…+88 Count for 120→128
and +58…+98 for 128→136. The difference between those increments
is −30…+49 Count. Introducing the cartridge page break adds
+39…+79 Count. The destination shift gives −20…+20 Count.
The unmask-to-callback, callback-to-post and post-to-receive
intervals independently span 222–417, 92–127 and 30–171 Count.

The 136-byte word taps resolve two publication windows. The first
prefix words are visible in 1,161–1,205 Count on one page and
1,221–1,264 on two pages. Transfer offset +128 is later at both
destinations, with envelopes of 1,249–1,287 and 1,304–1,347 Count.
At physical `0x1a6280`, the +8 destination puts that word at
transfer offset +120 and moves its visibility 40–126 Count earlier.
When the shifted tap instead follows transfer offset +128 to
`0x1a6288`, the signed interval is −40…+41 Count. At `0x1a627c`,
which stays in the prefix at both destinations, the signed interval is
−44…+43 Count. The pure raw IRQ brackets remain separate from these
potentially intrusive loads.

Under selected reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`,
both emulators pass all 304 data and device guard checks. Mupen
passes the timing grade and overlaps 21 of 24 unprobed raw console
IRQ envelopes. The three remaining misses are single-page 136-byte transfers. Ares
overlaps 4 of 24 and measures a nearly flat 120→128
increment on one page and +126…+182 Count for 128→136. Its
worst graded endpoint is 1,316 Count for a two-page 128-byte
IRQ against 1,234–1,272. The retained packet hashes are
`8d3e54420fc2a7050c8a3d96244f9cb8bb9e563517311b9d6259319b4fd8cc88`
for Mupen and
`e8b7e46e3522d9701d7f74856d13dc3451a4f1ea944f161a9a0a1d1cc3c7bf4b`
for Ares.

The initial integrated cartridge passed #1443 and #1599 in cold
Default, warm `ALL` and `SHUFFLE 1`. The shuffled #871 SI contention
upper endpoint reached +392 Count against its +380 bound. The
same-lease run of main `301bb0ec` reached +128 Count at the same
shuffle seed. The larger registry moved #871's launch flag from
`0x8007975c` to `0x800797bc` at the same sampler PCs. The sampler
accesses the flag between its device offers. The release layout puts
it at `0x8007f75c`, retaining its original D-cache index and 2 KiB page
offset. Only the launch flag uses this word in the gap below the overlay.

Two intermediate scratch builds hold the sampler PCs fixed while shifting
the flag from `0x8020775c` to `0x802077bc`. Both direct boots pass all 24
targeted repeats at the existing bound. The original-index layout spans
82–272 Count and the displaced one 84–247. The repeats leave the cause of
the original shuffled excursion unresolved. Moving the flag into the main
scratch arena changed the C caller's address calculation and moved
`accu_refresh_load` by 32 bytes. That intermediate build's #1217 reaches
212–229 Count against 375–470 and #1228/#1229 reach 592–610 Count against
370–420. Its #380 also reports a timing deviation in all three orders.
The below-overlay flag preserves the original GP-relative caller and
restores the linked refresh sampler PCs. That change alone leaves the
four flags in cold Default and warm `ALL`. The PI stage test keeps all
its mutable state in scratch. Moving that state originally displaced
the resident video and refresh state by 16 bytes. Aligning the existing
PI DMEM save area restores the earlier placements. The aligned ROM is
byte-identical to a link control that preserves the old small-data layout
with eight bytes of diagnostic padding. The released source restores that
layout by aligning the existing save area.

The initial warm batch also returned 45 Count in #1556 against
25–26. Its 5,072-byte overlay matches current main byte for byte.
The same-lease main held its #1556 grade and returned an existing
#1512 mismatch on startup. An earlier exact-main comparison had
already captured the same 45-Count #1556 sample.
[Historical main comparison](rdp-raster.md#crp2-crossed-cpu-rows-during-mapped-raster-service)

The aligned integrated ROM
`9902a9d366b526b1c9db653fd75b894760ec4fde3b07a7e09a0962e32fb99d24`
completes 1,377 rows in cold Default, warm `ALL` and `SHUFFLE 1`,
with 253 expected skips in each. #1443, #1599, #380, #871, #1217,
#1228 and #1229 pass in each order. The targeted #1599 run takes
77.59 ms including overlay load and cleanup. The host suite runs
170 checks with nine optional skips.

The shuffled batch records −249 Count in #822 against −245…−70,
and 65 Count in #1556 against 25–26. Both cohorts execute before
#1599 in that shuffle. Archived exact-main `632d49a` measured
−254 Count in shuffled #822 with the same bound. Archived exact-main
`7aa8944a` measured the identical 65 Count in `SHUFFLE 1` with a
byte-identical installed #1556 sampler. The current main and candidate
also have identical complete #1556 overlays. Both timing flags are
retained at their existing bounds. Same-lease main `301bb0ec` holds both
grades in all three orders and flags #1579 in the shuffled batch. #1579
passes in all three candidate orders.
[Earlier #822 qualification](rdp-raster.md#crp2-crossed-cpu-rows-during-mapped-raster-service)

The scope, ROMs, ELF, source bundle and raw records are in
`runs/3259fdbb7ffc1be0610b4cb3b62c7ed303c3f5bffa8d6ef204ac926dce092791`.
The addressed handoff SHA-256 is
`374f1afb3a77d3615a41cb7aae41eff44a6630a56391fe508c2746ab61ec207e`.

## RI_LATENCY readback and short SP DMA

The direct-SC64 setup uses NTSC with an Expansion Pak, four neutral
controllers, pinned libdragon `e356bf3f56f7` and an isolated EEPROM seed.
The read-only #2405 scope ROM is
`bb0f9bf493366d559d6a754992630fa68620b57a37a43737882bfef2bcb8ec8d`.
The equivalent ares and Mupen cold mailboxes both return four zero RI
words with the same reciprocal benign predecessors. Their exact loaded
components are retained under reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.

Both #2406 cold runs pass all 300 functional visits and the in-ROM
timing comparisons with the same active scope ROM
`f8d613998daba78f9b2610e540989b033b3a48448070d79496d2b66fa3c638a7`.
Their RLD1 packets have SHA-256
`2fd5a2148468e99df0f26c9389db1695e786d9c10dd93619e656e8c08ca18be3`
and `d27ec65300b71e28507b1e822592c3b87c2ab34d6eb6391a1df01545de50f11e`.
Both write preflights and every visit restore the original RI_LATENCY.
All 160 setting-minus-original pairs per boot retain intersecting release
and CPU opening brackets.

Isolated completion brackets match across all three settings. In the
136-byte clean-miss arm at slot 112, the original and same-value treatments
add 12–14 Count to the refill relative to dry. The reduced setting adds
4–5 Count and changes the signed CPU bracket by −10 to −8 Count relative
to the original, with two extra BUSY-loop iterations on the RSP. The
neighboring 96 and 144 cuts differ by at most 1 Count with the same
loop counts. The independent IRQ difference spans −1 to +20 Count at
slot 112. These measurements leave the internal burst length open.

The rebased integrated ROM
`ec8b4234b97c983a9f1b242d501ee9a9aec025e8c116a2bf690ec6bd35595879`
runs 1,379 rows with 254 expected skips in cold Default, same-boot warm
`ALL` and `SHUFFLE 1`. Default and warm `ALL` have zero failures.
#2405 matches in every order and its targeted USB run takes 1.18 ms
including overlay load and cleanup. #2406 remains opt-in. The host suite
runs 170 checks with nine optional skips.

The shuffled #817 result of +70 Count against +64 remains flagged at its
original bound. The short and long measured sampler instructions and
addresses are identical to current main. The earlier exact-main focused
comparison reproduces +75 Count under the same bound. The same-lease
current main `ede09d60` measures +50 Count in the shuffle and flags
#1556 at 43 Count against 25–26 in cold Default. The candidate passes
#1556 in all three orders. Both runs retain their original timing grades.
[Existing #817 baseline](cpu.md#mdu1-vr4300-multiply-and-divide-timing)

The scoped ROMs, raw packets, exact binaries and full-suite transcripts are
in `runs/f8d613998daba78f9b2610e540989b033b3a48448070d79496d2b66fa3c638a7`.
The addressed handoff SHA-256 is
`22136c30007f1e8616a300cb2f1756cb224ea360d6ccb5ec1e7ecae1c659c1d6`.

### RI_LATENCY continuation window

Both independent direct-SC64 boots of #2406 parameter `1` pass all
624 visits and the in-ROM score. All corresponding openings intersect
across boots. Each row brackets RI refresh from `0x7e3634` to
`0x7f3634`, reads VI_CURRENT zero and restores the original RI_LATENCY
word `0xf`. Each boot has 156 matched four-arm contention contrasts
covering both write treatments, all live lengths, all cuts and both
orders.

The 72- and 128-byte clean refills change by at most one Count under
setting `7` at all cuts. At slot 88 the clean 72-byte visit takes five
BUSY-loop iterations and the clean 128-byte visit takes six, at all
three settings. The clean 136-byte visit takes six or seven, with
CPU timing within one Count of dry. Its actual CPU opening is
45–49 Count after release. At slot 96 the 128- and 136-byte clean
refills both add 11–13 Count over dry in all three treatments.

| 136-byte clean miss slot | CPU Count, untouched | CPU Count, setting 7 | Signed 7 minus untouched | BUSY loops, untouched → 7 |
| --- | --- | --- | --- | --- |
| 110 | 27–28 | 27–28 | −1…+1 | 7 → 7 |
| 112 | 35–36 | 26–27 | −10…−8 | 5 → 7 |
| 114 | 35 | 25–26 | −10…−9 | 5 → 7 |
| 116 | 33–34 | 24–25 | −10…−8 | 5 → 7 |
| 118 | 32–33 | 23–24 | −10…−9 | 5 → 7 |
| 120 | 31–32 | 31–32 | 0…+1 | 5 → 5 |

The live-minus-dry difference of differences at slots 112–118 is
−10…−8 Count. Slot 112 opens at 57–61 Count after release. Over
that window the conservative setting-minus-original BREAK brackets
span −2…+20 Count, including zero. At slot 120 the two earlier
calibration boots also observed a reciprocal seven-loop result with
a −9 Count refill contrast. The scored warm repeat observes both
classes: −8 Count with seven loops and 0 Count with five loops. Their
CPU openings intersect. The grade retains both measured joint outcomes.
The data localize a setting-sensitive arbitration window for this
136-byte placement. Its internal grant boundary and any linear
relationship to the nibble remain unmeasured.

The scoped ROM SHA-256 is
`59946716b6de0db4f44be8b04b3f8d6015184c2ea6f296a7281dbcbd2d9bbe06`.
Raw cold packet hashes are
`fe04e37378ee0890400fe6cd9ad466dd6683c1e3a3127a93f17b480495334cff`
and
`40aa6bbba73fb0adb466e5fee5558be91afe3cee92df68d3b01b4e4ead8e56be`.
The exact binaries, both pairs of cold packets and signed comparisons
are in `runs/59946716b6de0db4f44be8b04b3f8d6015184c2ea6f296a7281dbcbd2d9bbe06`.
The addressed handoff revision is
`e1b13f9e3ba1d3133611ec18b82971161fe9cc49bf027d1821258875e0c8b61a`.

## RI status and error latches

The read-only #2407 and explicit #2408 scopes use direct SummerCart64
NTSC cold boots with an Expansion Pak. The tested read-only ROM is
`46975265e118248180b62409e704f600c702f986ec6f91701f4586b2e9b7f8eb`;
the active ROM is
`8cb91b781951209eba85fc0cdb73e3569b2a5f85c2a7a4fe8c68149bef5398c6`.
The two predecessor values are MI_VERSION `0x02020102` and
PI_BSD_DOM1_LAT `0x00000040`. Both orders preserve the initial
`0x07` ERROR and `0x1f` CURRENT_LOAD. BANK_STATUS's low byte
is `0xff` while its high bits change among the snapshots.

With ERROR cleared, each absent access at `0x00be0804` returns zero
and sets ERROR `0x05`, retained by both reads. The installed and
MMIO controls leave ERROR clear. Both zero and one writes clear the
latch. With STOP_R asserted, CURRENT_LOAD is `0x1e` when ERROR bit
0 is clear and `0x1f` when set. With STOP_R cleared it is `0x16`
and `0x17` respectively. STOP_T alone leaves the observed bits
unchanged. The original MODE reads back as `0x0e` after all active
visits. This addresses the out-of-range read class as a whole and
leaves ACK/NACK attribution open.

Both active cold boots pass all 56 functional and timing visits. The
single-load brackets are 7–8 Count for MI_VERSION, 18 for installed
RDRAM and 17–18 for the absent target on both boots. Their raw packet
hashes are
`d895cc6bb18e1acdc6fd17242b4a928ecda148de491309dca268bb23cd93cbac`
and `ca60dba95d98911ecbf810386836c28c202de5f7106dec4f430b9cacaa561a1a`.

The pinned ares and Mupen reference stacks both complete 56 active
visits with the exact scoped ROM. Both expose zero for BANK_STATUS
and leave the error latch clear after absent reads. Ares reproduces
the STOP_R-dependent CURRENT_LOAD bits with ERROR clear. Mupen
returns zero at CURRENT_LOAD and retains a one written to ERROR.
The reference lock SHA-256 is
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.

The integrated ROM
`5a40c013c2bc8a9cae483469abb2b1946ff04897d28595ec7ba2027350e1cb11`
completes 1,381 rows with 255 expected skips in cold Default, same-boot
warm `ALL` and `SHUFFLE 1`. #2407, #2405 and #1595 match in all
three orders. #2408 remains opt-in. The targeted #2407 USB run takes
2.02 ms including overlay loading and cleanup. The host suite runs
170 checks with nine optional skips.

The exact `c725ff04` main ROM completed 1,379 rows in all three
batches in the same lease. The candidate retains the existing #1217
timing flags at 337 Count in cold Default and warm `ALL`, and
319 Count in the shuffle. Earlier exact main reported the same 337.
The same-lease phase-8 reverse-order pair shares the candidate's
launch aperture, RI snapshots, parity and terminal cursor in the
shuffle. Enabled completion is [7,754, 7,992] Count on both ROMs;
disabled completion is [7,434, 7,673] and [7,360, 7,598], respectively.
The measured sampler bytes and addresses match. The candidate
shuffle's #822 value of −249 Count is also a previously reproduced
excursion with the same installed sampler. Both original grades
are retained. [Existing #1217 baseline](cpu.md#rwo1-resident-loadstore-address-overlap) ·
[Existing #822 baseline](rdp-raster.md#crp2-crossed-cpu-rows-during-mapped-raster-service)

The ROMs, ELF, raw captures, native identities and decoded packets
are under
`runs/8cb91b781951209eba85fc0cdb73e3569b2a5f85c2a7a4fe8c68149bef5398c6`.
The addressed handoff SHA-256 is
`0d57243ca5eaf2623e2324d96d08a8579820e4f25763123674d891af33f56a7a`.

## Programmed RI refresh delays

On-demand #2409 RFD1 completed 180 reciprocal visits in each of two
independent NTSC direct SummerCart64 boots. The separate no-write stock
ROM completed 60. The parked-SP preflight, original writable RI_REFRESH
fields, RI_ERROR, SP payload and terminal cursor, and RDRAM guards passed
on all three boots. BANK_STATUS read 0x00ff after every clean preparation
and 0x20ff after every committed store, starting at 0x00ff in both cases.
[Guest and decoder](../refresh.md#programmed-ri-refresh-delays)

At the projected zero-age CPU-only cut, these signed programmed-minus-sham
contrasts repeat at the same placement and visit order on both boots. The
independent opening-to-edge and write-to-edge brackets overlap within each
pair.

| Field increment and preparation | Physical demand | Visit order | Boot A | Boot B |
| --- | --- | --- | ---: | ---: |
| Dirty +8, committed store | 0x501080, anchor bank half | Forward | +6 | +5 |
| Dirty +8, committed store | 0x401080, sibling half | Reverse | +6 | +6 |
| Clean +8, clean row | 0x501080, anchor bank half | Forward | +26 | +25 |
| Clean +8, clean row | 0x501080, anchor bank half | Reverse | +29 | +29 |

Other near-edge cohorts include zero and negative contrasts. The no-write
stock CPU loads take 24–47 Count at the zero-age cut. The late CPU-only
cut takes 18–19 Count across all settings. At the +24 cut, the stock SP
read increases the paired CPU span by +7…+19 Count. The corresponding
SP BREAK witness is 148–169 Count from HALT release. The independent
phase witnesses and raw individual brackets leave the units of the
programmable fields and the arbitration order open.

The exact programmed ROM is
`d07e6c6a2c533d438fb84501806b621e15fb9540a656839b1b13a33a007c4982`.
Ares completes 180 visits and reports −1…+1 Count for both programmed
differences. Mupen times out before the first programmed write while
waiting for the initial BANK transition. Its partial packet preserves
that timeout. The two pinned stacks use reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.

The integrated ROM
`8beb9fc3ee65a6f6c0ad60584c2d2285f77e28aae0f46f3754424defa99348a8`
passes all 1,382 cold Default and 1,382 warm ALL rows, including 256
expected skips per batch. Hardware and native packets, the scoped ROMs,
matched intervals and full-suite evidence are in
`runs/d07e6c6a2c533d438fb84501806b621e15fb9540a656839b1b13a33a007c4982`.
The addressed handoff revision is
`aad8dbe199f632a3b69bae590b5f43feaecc3f176275d0279f82cc0ce8200183`.

## PSP1 autonomous SP DMA during a CPU PIF read

The tested ROM, built from `aa57236340093a55a048e052ae3520ed9de4bbbe`
with SDK `e356bf3f56f7` and no exclusions, has SHA-256
`8a160e71c93d37298d343833c9925abafc71a5c21e5fe66fdc56d7932a77cc84`.
Two independent direct-SummerCart64 boots used the original NTSC N64,
Expansion Pak, four neutral controllers and an isolated 4 Kbit EEPROM
seed. Both boots passed all 336 idle-SI and 512 active-RD64B visits.
Boot B reversed the profile order. Each profile reverses the visit order
within the ROM.

| CPU bracket | SI idle (Count) | After RD64B offer (Count) |
| --- | ---: | ---: |
| Register-only dry | 2 | 2 |
| MI_INTR | 7–8 | 7–8 |
| PIF data LW | 979–1,074 | 8,932–9,060 |

The CPU LW opens at +261…262 Count from release after a sampled
28–31 Count RI bank-edge bracket. The 200- and 336-iteration
worker delays give conservative earliest offers at +450 and +756
Count. In every one of these interior visits, the worker saw
both DMA tags and BUSY clear at its last tap and had already
raised SP IRQ at the first post-load Cause read. That Cause
bracket closes one Count after the load close. The last local
BUSY sample precedes BREAK by at least 32 RSP scalar slots.
This puts DMA publication and retirement inside the pending CPU
load on both boots, including with RD64B. The tested RDRAM-to-DMEM
path remains available during the CPU PIF wait.

In RD64B-only dry visits, the early post-BREAK status is
`0x141`. The other dry visits and all PIF visits observe
settled SI_STATUS `0x1000` at that cut. All active visits return
the same guarded 64-byte SI packet. At matched RI and CPU
openings, RD64B adds +7,890…+8,054 Count to the PIF data read,
with an unchanged dry bracket and a −1…+1 Count MI contrast.

The edge comparisons use each boot's actual RI sample words, sampled
edge width, release timing and CPU opening. All 113 matched late SP IRQ
contrasts between PIF and dry or MI include zero. There are sparse
local slot-18 changes, also seen between RD64B-only dry repeats.
The PIF-specific local changes lack a cross-boot repeat at the same
captured phase. A short request or return conflict remains unresolved
inside the observer resolution. The packet retains the raw intervals
and taps for both edges.

Exact ROM, ELF, both boot packets, release transcripts and comparisons
are under
`runs/8a160e71c93d37298d343833c9925abafc71a5c21e5fe66fdc56d7932a77cc84`.

The same ROM passed the full 1,406-row cold Default and same-boot warm
ALL batches, each with 257 expected skips and zero failures. Both
verdict tables agree with the archived main results by test ID.
The host suite ran 178 checks with nine optional skips.

## PRS1 cartridge word return and SP DMA

#2510 pairs an aligned cartridge-header LW with a duration-matched
ALU path and an SP-only completion observer. Both DMA directions
use the same incoming and outgoing guards and the same release
and launch sites. The two BANK-relative strata use 384 and 1,024
Count. Each stratum runs in both directions through the arm list.
Fixed CPU runways produce both 259- and 260-Count access openings
at each BANK-relative launch age and in each visit order.
[Fixture and commands](../contention.md#cartridge-word-return-and-sp-dma)

The direct SummerCart64 boot uses firmware 2.20.2 and inherited
Domain 1 LAT/PWD/PGS/RLS `40/12/07/03`. The uncached load returns
`80371240`, advances PI_CART_ADDR to `10000004`, and leaves
PI_STATUS idle. The parked LW takes 218–219 CPU clocks and the
elapsed ALU sham takes 219. The normal 64-byte overlap visits
take 218–219 CPU clocks. Other scored cart brackets allow up
to 220 clocks. The 256-byte write at a 440-slot RSP delay takes
221–222 clocks when the CPU opens at 259 Count. At the 260-Count
opening it takes 219–220 clocks. The ALU sham takes 219 clocks at
both openings. The two observed 111-Count reads from the initial
qualification build were confined to that earlier opening.

At the 376-slot runway, the conservative earliest launch is about
30 Count after the opening stamp. In the cart visit the RSP sees
DMA_BUSY clear early enough to finish its fixed IRQ tail before
the first post-load Cause read. This bounds launch and completion
inside the cart access for both directions. These intersections
rule out occupation of the SP DMA path for the entire cart access
in this fixture. They admit finer contention that the Count and
BUSY brackets cannot resolve.

At the 448-slot return cut, the offer marker is present at the first
post-access Cause read and SP_DMA_BUSY is still set on the subsequent
CPU read for the 128-byte read and 256-byte write. Both are observed
in the ALU controls as well. The cart bracket stays within the ordinary
timing band at this cut. The offer and BUSY observations bracket CPU
return without assigning the delay at the earlier write cut to a
particular bus grant.

The sealed ares build `60ed3f60` loads the idle word in 137 Count
and advances PI_CART_ADDR. At the 448-slot cut its post-load BUSY
sample is clear in both directions. The sealed Mupen build
`b2c425a6` reads back PGS `37` and takes seven Count. The archived
PI field-width fix `696bf817` reads back PGS `07` and moves the idle
word to 113 Count. Both Mupen builds leave PI_CART_ADDR at its
pre-load value and observe a clear post-load BUSY at that cut.
The same standalone Accu64 ROM was used for all three comparisons.

Two independent original NTSC Expansion Pak cold boots passed all
880 arms each on scope ROM
`450027d4929fe2e2a33e9a706b30a8111cc709498458af0288678b3d3b79b28e`.
The raw packet SHA-256 values are
`537892d191fb6ebda527b82c12bf092c8feb26f4f39dac180476f2830ac49c63`
and `15989efe31c46a74cbf1a78b73ee33dc586dd2f7aba2616506366c8f0607c6ac`.
The cold compact scope passed all 136 arms and covered both opening
ages at the 440-slot and 448-slot cuts. The warm Default dispatch
passed in 86.878 ms.
The #2471 CPW1 holdout matched all 288 arms from both archived
console runs, including the 108-Count cartridge NOP slope.
The branch base and candidate place the identical CPW1 bodies at
`0x3f4950`. At that placement the existing CPW1 cartridge timing
check retains raw observations because its calibration is aligned
to 512 bytes.
Source revisions, exact ROMs, console and emulator captures, and the
compact and CPW1 holdouts are archived under
`Accu64Validation/runs/f060f14d0cbb8921f519833483f7e9129c2366d4376590b5b7ef181b0e8f82a8/`.

### PI return shift at fixed CPU opening

Both direct NTSC SummerCart64 boots passed all 378 visits in reciprocal
order. The parked, marker, and separate BREAK visits had the same
realized 259-Count opening, with all six release and LW phases
represented and matching RI BANK brackets across the boots. The
parked LW times were 218–219, 219–220, and 221–222 CPU clocks at LAT
`40`, `41`, and `42`. Every ALU control took 219 clocks.

The +3-clock stretch moved one RSP issue slot later per LAT increment.
The columns group the six observed LW phases by their residue modulo
three CPU clocks from the guarded DPC origin. Each entry is the RSP
delay, in scalar slots, that reproduced the full stretch.

| LAT | LW phase 0 or 3 | LW phase 1 or 4 | LW phase 2 or 5 |
| --- | ---: | ---: | ---: |
| `40` | 439 | 440 | 440 |
| `41` | 440 | 441 | 441 |
| `42` | 441 | 442 | 442 |

At 448 slots all active LW visits matched the parked duration even
though the ensuing CPU BUSY tap was set. The marker and completion
visits agreed on duration and BUSY at every cut, with four local RSP
polls each. These comparisons locate the stretch relative to the PI
reply and SP offer. The BUSY and BREAK brackets leave the individual
bus grant unresolved.

The archived ares and Mupen trials matched the parked LW at every
phase on the exact forward ROM. Ares moved its stretch to later cuts
and added +9…+13 clocks at 448 slots. Mupen missed every live-minus-
parked stretch. Each engine completed the functional guards and
failed the timing grade. The ROM scorer replay rejects a removed
stretch in 68 visits per boot, an unshifted base-LAT collision in 76,
and a uniform three-clock charge in 144. Altering either the sampled
BUSY bit or the completion poll count is rejected in all 180 affected
visits per boot. Cold and warm Default retain the original 441-slot
grade. The warm full matrix passed all 880 visits.

The exact ROM, reciprocal packets, native comparisons, and scorer
replay are archived under
`Accu64Validation/runs/pi-return-moving-sp-offer-16cc7523e2ea-scoped/`.

## DBR1 cartridge reply and posted SP write

Two independent NTSC Expansion Pak direct SummerCart64 boots passed
all 968 #4021 visits in reciprocal starting orders. The 24-visit
compact cold cartridge passed and the compact USB Default dispatch
took 50.814 ms. The console used firmware 2.20.2 and inherited PI
Domain 1 LAT/PWD/PGS/RLS `40/12/07/03`. The release bracket was
187–190 Count after the upper rising RI BANK stamp. Both boots
retained raw BANK `0x007f3634` at launch with automatic refresh
enabled. VI_CONTROL and H_START were zero during the measured
interval. The CPU opens at release +153…155 Count in both programmed
half-cycle placements. [Fixture and commands](../contention.md#cartridge-reply-and-posted-sp-write)

| CPU endpoint | Open to dependent return, CPU clocks | Return from release, Count |
| --- | ---: | ---: |
| MI_VERSION | 15 | 160…162 |
| Cartridge, stock LAT | 218 | 262…264 |
| Cartridge, LAT +0x20 | 266 | 286…288 |

Every one of the 308 matched LAT contrasts per boot is +48 CPU clocks.
The 272 matched posted-write contrasts and 288 DMA-versus-parked
cart contrasts per boot are zero. The early SW issue bracket is
+136…139 Count and the near bracket is +147…150. Both precede the CPU
read. At the RSP's cut with 47 pre-loop iterations the early store is
visible and the near store is still old. At 51 both are visible.
The matched no-store BREAK brackets for those cuts are +157…164
and +166…173 Count. The post-return store leaves the old word at
the 85-iteration cut with stock LAT and first shows the new word at
89. With LAT +0x20 it is old at 93 and new at 97. Equal-data controls
read the original word. BREAK follows the local tap and supplies
an upper bound on that tap.

The solo one-qword DMA calibration with 80 pre-loop iterations puts
the short tap's BREAK at +256…263 Count, before the slow CPU return.
At that launch position and at 86 iterations, the outbound RSP
tap sees BUSY at post-loop cut 1 and idle at 4. The inbound tap
sees the old DMEM tag at both cuts and the new tag at 10. Normal
and next-row primers show the same cart response and local samples
as the matched controls. The independent CPU backing-word visit
sees the new outbound word through launch 80 and the old word
at launches 86 and 92. At those two later launches, the additional
RDRAM load costs +8 CPU clocks with the next-row primer. The backing
read is itself a memory request.

The calibrated solo offer bounds and the live RSP witnesses show
that DMA can progress during a pending cartridge LW. The actual
PI data-ready and DMA bus-grant apertures remain unresolved. The
zero CPU timing contrasts leave the order of two simultaneous ready
data transfers open. The CPU SW positions only exercise the two
sides of dependent return that the issuing CPU can reach.

The same-ROM ares and Mupen replays match the CPU durations and pass
the scored rows. At the 47-iteration store cut ares sees the near
tag early and Mupen still sees the old early tag. Cart and DMA solo
arms reproduce the ares early clear BUSY tap and the later Mupen BUSY
tap in one primer stratum. These are sample differences at the
programmed apertures. The emulator packets do not establish physical
bus-grant times.

Exact ROMs, raw packets, signed contrast tables, native identities
and compact controls are archived under
`Accu64Validation/runs/dbus-reply-write-turn-c0ca1bc5d735-scoped/`.

## DRT1 a phase-dependent cartridge reply and SP transfer

Two direct SummerCart64 NTSC Expansion Pak cold boots passed
all 868 #4040 visits. Each boot includes both visit orders. The
60-visit compact packet passed, and the unselected ROM's Default
dispatch took 65.250 ms from USB RUN to test end.

| Scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `37b3be83c5f64fb1c31cb931966d27fe238a9714cd8f04d5f5ad464fc18eddbd` | `2751e36372a55c6b5006b84970ccad4be01ca9991765bac1e7c0aebe140ccab3` |
| Reverse | `f00a4199a27cc6291d5e953201680263ed32c6c670cc5210ae22ef9ddbc38d4b` | `55575cb0a713561dcd7d806972e6dfb7b56d734a81c38b2d601b40e4d24bdbc2` |
| Compact | `0fd13beefb2a093dde108899a9e656848faea369c4188af7a6733822eb5ac49e` | `b7b014afd3c17468010771f809b32febcb7e05d75687eac208c58563cf3451d2` |

For the calibrated SummerCart64 Domain 1 settings `40/12/07/03`,
the quiet cartridge header LW and its dependent OR take 218,
224, 230, and 236 CPU clocks at LAT increments 0, 4, 8, and 12.
Both the incoming and outgoing transfers change that cost at two
tested alignments. The table gives the signed dependent-return
contrast to the phase-matched quiet visit, in CPU clocks.
An empty cell indicates an exchange the matrix leaves open.

| Resident pre-offer NOP slots | Stock LAT | LAT +4 | LAT +8 | LAT +12 |
| --- | ---: | ---: | ---: | ---: |
| 300 | 0 | 0 | | |
| 320 | +1 | 0 | | |
| 324 | 0 | +1 | 0 | 0 |
| 328 | 0 | 0 | | |
| 348 | 0 | 0 | | |

At the same CPU opening, LAT +4 moves the quiet return three Count
later. Four additional RSP slots move the SP offer three nominal
Count later. The one-clock result follows that matched movement
in both directions. The MI_VERSION control is 15 CPU clocks.
The same-value DMEM store retains the one-clock contrast in the
active LAT +4 cell. No-DMA shams and empty commands retain their
quiet cartridge return. The RSP reads the staged END through its
private route and posts BREAK by the post-read Cause sample in
all four LAT +4 and all four LAT +12 visits per boot. CPU END
writes use the separately bracketed pre-load slot, and CBS1
supplies the independent autonomous PI command holdout.

The CPU worker starts at `0x801a8000`, with the near SW at
`0x801a83c0` and the dependent read opening at `0x801a83f0`.
The RSP starts at IMEM `0x680`, offers at `0xc18`, samples at
`0xca4` and breaks at `0xe34`. The SP qword is at RDRAM
`0x1bb338`, with the uncached same-row primer at `0xa01bb3b8`.
Checked Count triplets tie SP release to phases 0 and 3 of
the guarded DPC origin and the CPU issue to the complementary
phases. After the prime the worker uses cached instructions and
trace slots around the SP release and the selected reads or
posted-store control. The rising RI BANK
bracket spans 30–33 Count in the full scopes and the release opens
187–190 Count after its upper stamp. RI readback is `0x007f3634`
at launch. The compact path retains the same origin and triplets.

At the shortest cuts the incoming DMEM tag is old. It is new at
cut 24. The independent early inbound BUSY visit sees asserted;
cut 24 sees clear. Outbound BUSY stays asserted at cuts 0 and 4,
and is clear at 12 and 24. In the outbound backing arm the CPU
substitutes a single RDRAM read for the cartridge load. The
intermediate backing accesses can perturb the read duration. At
pre-offer 324 and backing delay 204, the late probe returns the
new word with 14 extra CPU clocks over the parked backing read.
Each cartridge visit retains its own Count and Cause endpoints,
and the fixed-work RSP marker compares the optional observers.
Across 88 phase-matched observer pairs per boot, the dependent CPU
return is unchanged. The signed BREAK apertures admit −8 to +12
Count across the pairs.

In the positive stock/LAT +4 settings, donors bracket the offer
slot at +242…259 and +245…263 Count after release. The corresponding
dependent returns are +262…264 and +265…267 Count. The transfer's
BUSY and data-visible intervals overlap the return neighborhood.
The one-clock shift
therefore bounds the tested interaction to the translated
reply/payload window. It leaves the internal ready time,
the precise grant slot, and the source of that one clock
unresolved.

The DBR1 #4021/1 and CBS1 #4032/1 holdouts reproduce all 968
and 584 normalized timing and data observations. The pinned ares
and Mupen64Plus replay all 868 visits in either starting order
and miss the same 72 one-clock cartridge effects. The ROM applies
the exact cartridge timing table on the calibrated SummerCart64
identity. The archived Mupen replay passes the device and data
checks. Ares reports outbound BUSY clear at 140 short cuts where
hardware reports asserted, and differs in six early backing cases
per sweep. The host suite ran 480 tests with 42 optional skips.

The exact ROMs, request revision, raw scopes, signed apertures and
native component receipts are in
`Accu64Validation/runs/dbr1-ready-reply-direction-turn-dae3fb0d9583-scoped/`.
[Fixture and scope selectors](../contention.md#cartridge-reply-and-sp-data-direction)

### Two-sided DRT1 Default checks

The 80-visit compact scope passed on NTSC Expansion Pak with the
calibrated SummerCart64. Ordinary #4040 reported MATCH in 68.169 ms.
Two ordinary dispatches on a separate boot returned MATCH in 68.708
and 48.727 ms with all 80 raw visits passing in each dispatch. Both
868-visit expanded scopes retain the original timed and terminal
tuples. The compact path includes both visit orders and SP release
phases 0 and 3 at stock LAT and LAT +4. Its 30–33 Count rising RI
BANK brackets put release 187–190 Count after the upper stamp.

With pre-offer 324 and CPU delay 104, the inbound DMEM word is
`0x18be751b` at cut 12 and `0x79603c82` at cut 24. Outbound BUSY
is 1 at cut 4 and 0 at cut 24. The native archive shows m882
publishing too late at cut 24 and m883 publishing too early at
cut 12. Replaying those words and the early-clear m883 BUSY tap
through the production check rejects eight of eight relevant visits
per compact dispatch. An injected late-clear violation also rejects
eight visits. These are exact sampled states from separate launches
with checked setup and qword payloads. They bracket the visible
transitions between cuts, with cycle-level attribution left open.

[Raw receipts and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/drt1-two-sided-local-release-59190b355e37-scoped/README.md>)

## PSR1 CPU register access across SP DMA return

The tested source is `b1d1814119812949e560497ede69b4cad233f440` with
SDK `e356bf3f56f7` and no test exclusions. ROM SHA-256 is
`ddfe8ce0e122aa295a887800c2b55f3af14e6dd4f32da0c2d24d5a3cca3400b7`.
Both original NTSC Expansion Pak direct SummerCart64 boots, with
four neutral controllers and the isolated 4 Kbit EEPROM seed, pass
all 1,184 scoped visits. The physical source is `0x1bb330`, the
local destination is `0x200`, and the cached CPU LW is at
`0x801db284`. VI is stopped, and the CPU primes the source before
releasing the resident RSP.

The parked SP_STATUS bracket takes 26–27 CPU clocks. The launch
cuts at +114…118 Count from release take 29–30 in the delayed
phase for both 8 and 128 bytes. All 11 positive paired live-minus-parked
contrasts are +3 CPU clocks, including three pairs with exact
recorded phase. The other 38 matched SP_STATUS contrasts are zero.
All 49 matched MI_INTR contrasts are zero, with the absolute
MI_INTR bracket at 15–16 CPU clocks. Dry is four CPU clocks.

At the 128-byte +114 Count opening, both boots reproduce a
phase-matched SP_STATUS local shift in the same reciprocal 800-Count
refresh stratum. Its head is old at slot 18 and its tail is old at
slot 32. The paired dry visit sees new at both slots. This is an early
collision that can affect the first publication as well as the tail.
The 8-byte head also moves across slot 18 on both boots. In separate
BUSY-only visits, boot A includes a +114 Count match with BUSY set
at slot 24 against clear in the dry arm. Boot B has the same two
slot-24 BUSY-set observations among its raw rows, with different
matching control apertures. BUSY brackets describe those visits.

The word-only 128-byte visits have old tails through slot 30 and
new tails by slot 35 on both boots. In the same-page 256-byte
control, the marked and word-only schedules agree on head and tail:
new head at slot 18, old tail at slot 43 and new tail at slot 51.
At +142…143 Count the positive pre-load Cause sample confirms head
visibility before the CPU test slot. At the closest confirmed
opening, the earliest possible old-tail sample precedes the CPU
issue upper bound by four CPU clocks. This leaves a later tail-only collision
unresolved. The matched late CPU return intervals stay in the
parked bracket.

The initial scout retained the prior SP_DRAM_ADDR in parked visits,
which carry no DMA offer. The next cartridge showed wider word-edge
variation than the first scout. The final ROM grades the stable
endpoints and keeps the intermediate words and BUSY states.
The 160-visit Default subset retains the early/late and parked
controls plus the independent short/long word and BUSY checks.
Its guarded #2433 runtime is 112.36–113.17 ms across six repeats
following the explicit PSR1 scope. The two focused replay orders
also passed #2433. The scheduler skipped on-demand #1507 in both.

The ROM, ELF, two boot packets, exact and intersecting-phase
comparisons, and the earlier captures are in
`runs/ddfe8ce0e122aa295a887800c2b55f3af14e6dd4f32da0c2d24d5a3cca3400b7`.

The exact ROM also passed 1,406 cold Default and 1,406 same-boot warm
ALL rows, each with zero failures and 257 expected skips. Both verdict
tables agree with the archived main by test ID. The host suite ran 178
checks with nine optional skips.

### CBA1 reciprocal commands with idle DMA

The forward scoped ROM SHA-256 is
`d9903e0e266c6d3fbe3b37a322303d134a54968e51870d85f09d9aef68191ad8`.
The two reciprocal cold direct SummerCart64 NTSC Expansion Pak boots
each cover 1,854 visits. The fixture keeps the mapped DPC frozen with
an old empty range at `0x1b6400` and a pending START at `0x1b6408`.
Only an END equal to the pending START can change the latch. DMA_BUSY
is clear, the range remains empty, and the guard words and terminal
IRQ agree in the solo and paired visits. The frozen empty setup can
retain PIPE_BUSY while those fetch and cursor witnesses are idle.

The RSP issues from slot 64 at IMEM `0x280`. In the earliest and latest
matched arms the CPU offer is at 78 and 144 CPU clocks after the
pre-release timestamp, respectively. The separate donor publication
limits are after 92 and by 130–131 CPU clocks. The donor limits include
the local write and CPU load path. The same-register SP_STATUS pair
shows only the CPU's SIG0 at RSP tap 63 in the early arm and only the
RSP's SIG1 at tap 65 in the late arm. Each isolated command leaves its
own terminal marker.

For the primary pair at release phase 0, the CPU's last visible offer
at tap 63 is at 100 CPU clocks from the pre-release stamp. Moving the
offer to 101 clocks places the CPU signal and DPC END transition in the
same programmed tap interval, after slot 63 and by slot 65. At an offer
of 104 clocks the DPC observation is new at slot 65, while the CPU
signal is old at 65 and new at 66. The intervals meet at slot 65. At
the later cut of 108 clocks they have a one-slot gap on the programmed
tap grid. The corresponding CPU timing thresholds at release phases
1 and 4 occur one CPU clock earlier. These visibility intervals
leave the sub-slot acceptance times and the C-bus tie order unresolved.

Across the sampled solo and paired reply openings, SP_STATUS and
DPC_END take 27 or 28 CPU clocks by release-relative opening phase.
MI_VERSION takes 16 or 17 and the register sham takes five. The 135
matched CPU-only/paired reply comparisons agree exactly. The reversed
endpoint assignment, same-register pair, and read-only RSP DPC_END
route all retain their independent markers. The result characterizes
the observed routes and apertures, including the possible private DP
path.

The 468-visit Default selection passed compact dispatch in 128.737 ms
and a warm repeat after PSC1 in 122.002 ms. PSC1, PSS1, and MIS1 all
passed their scoped holdouts. Both sealed reference models completed
both ROM selections and disagreed with the visibility and timing
grades.

The exact ROMs, CPU and RSP stamps, reciprocal signed apertures, and
native-model and holdout receipts are in the archive under
`cbus-reciprocal-command-acceptance-scoped`.
[Fixture](../contention.md#reciprocal-register-commands-with-idle-dma)

### CBO1 conflicting writes and shared address staging

Both reciprocal direct SummerCart64 NTSC Expansion Pak boots passed
all 1,410 visits of [#4022 parameters 3 and 4](../contention.md#conflicting-and-disjoint-command-order).
They scanned six release phases using the guarded DPC origin and
actual CPU store stamps. Both initial SIG2 states and both set/clear
assignments gave the following boundaries. Times are CPU clocks
from the pre-release witness.

| Release phases | Last RSP-last offer | SIG2 retained its initial value | First CPU-last offer |
| --- | ---: | ---: | ---: |
| 0 and 3 | 102 | 103 | 104 |
| 1 and 4 | 101 | 102 | 103 |
| 2 and 5 | 101 | 102–103 | 104 |

Both issuer tags appeared at every opening, including the 16
matched phase and set/clear comparisons with initial-state
retention. In the two disjoint SP address arms, the deferred
8-byte DMA verified both new operands in 152 visits and only the
CPU's in 16. In the paired visits, each CPU-only outcome shared
the release phase and opening that retained SIG2 in the conflicting
test. Exchanging the two destinations retained that result. Both cursors stayed
parked during the collision, and the later tagged transfer
identified the staged operands independently.

The SP and empty DPC publication windows overlap or touch at the
boundary taps. With the CPU offer at +104 clocks in release phase 0,
the two visibility bounds meet at RSP slot 65. A positive publication
gap remains unresolved.
The deferred DMA establishes stage acceptance on the shared SP
path, with the upper bound from its length offer and SYNC. The
measurements leave the exact sub-slot interval and the C-bus tie
rule for other endpoints open. Local taps shifted the terminal
bracket by up to ten CPU clocks without changing the observed
effects. The 36 independent address-register and MI_VERSION
reads had identical durations with the RSP command present and
absent in each reciprocal run.

The two pinned native engines both missed initial-state retention
and retained both address writes at the 16 CPU-only cuts. Across
each exact ROM, ares 487 missed 104 SP_STATUS grades and Mupen
487 missed 88. Both missed 16 staged-operand grades.

Exact ROMs, raw captures, model identities and the phase comparison
are archived in
`Accu64Validation/runs/cba1-same-target-command-order-scoped/`.
The request SHA-256 is
`f1993b64be8f1f72d5e22c09a713f7db10b18958f0e338fbaae91c3d103d907a`.

### PSC1 single CPU MMIO probes at SP launch

The forward and reverse #2433 captures each execute 1,713
visits on independent original NTSC SummerCart64 cold boots.
The CPU opening stays at +116 Count from the pre-release stamp,
with the high Count half. The post-SYNC release stamp narrows
the release-to-opening Count interval to 113–116. Both measured RI
strata, +160 and +800, use a rising BANK edge and an uncached
prime at `0x1bb330`. The RSP enters at `0x680` and the CPU reads
from the original PSR1 LW PC `0x801db284`.
Each boot has 1,204 within-boot contrasts with overlapping
apertures, including 40 and 45 with identical phase keys.
All 1,713 reciprocal visits overlap the corresponding apertures
and agree on recovered CPU clocks and the independent local samples.

These are live-minus-parked CPU clocks for SP_STATUS, parked
DPC_CLOCK, and stopped VI_CURRENT. All three match in every
measured DMA geometry. Parked is 26 clocks for each endpoint.
MI_INTR is 15 clocks with DMA live or parked. Dry is four clocks.

| Shift from RSP slot 145 | −4 | −3 | −2 | −1 | 0 | +1 | +2 | +3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 8-byte read | 0 | +1 | +3 | +4 | +3 | +3 | +3 | 0 |
| 128-byte read and both write sizes | — | +1 | +3 | +4 | +3 | +3 | +3 | 0 |

The −4 and +3 cuts bound the six positive sampled shifts.
All farther 8-byte flanks are zero. The interval holds when
transfer length and direction change, and extends to the DPC
and VI register reads. This places part of the observed
interaction on a path shared across devices. The sweep changes
the programmed RSP issue time by one RCP clock at a time and
retains the CPU release bracket. The CPU reply and local SP
effects can also include a response or arbitration delay.
The command acceptance edge and exact tie ordering remain
unresolved.

In separate local observer visits, at shift zero the three
shared-endpoint reads see the old 8-byte head and tail at slot
18 and a busy DMA where the dry controls see the new words
and a clear flag. For the 128-byte read, the old head at 18
and old tail at 32 are independently delayed. MI_INTR follows
the dry witnesses.

At shift +3, CPU-only observations are back at 26 clocks.
The corresponding local observer visits take 27 clocks with
those same three MMIO probes and retain the delayed incoming
word observations. They also catch outgoing BUSY set at slot
12 for 8 bytes and slot 26 for 128 bytes, where the dry and
MI_INTR visits have cleared. Keep the single-tap data separate
from the CPU-only return measurements.

The existing PSR1 parameter 7 cold holdout passes 1,184
visits at its original addresses. #2433 Default passes in
the cold scope, the warm dispatch, and the `500 2433 501`
reordered control. The initial twelve-visit Default dispatch
passed the guest grade and took 202.156 ms over USB. The
four-visit Default dispatch takes 190.789 ms against the
200 ms preflight budget. Both longer scope packets retain all
CPU and independent SP observer visits.

| Cold scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| PSC1 forward | `96b19c9b3d163b6e64594013a1af805f841e499d6e3b43801aa041bbdecaa358` | `2000db717fe82275c9457a519ae347110b729b3c79537aa2f3cb430f5d5e1f6b` |
| PSC1 reverse | `9934899831148db622bfa79d4cd5259676c1fe7bb8e69144e7c0769b2e8787c7` | `2d4e0c6d3a427319f9dae4985033775f59904db849fc166b88b94451295a7dc2` |
| PSR1 holdout | `1e319a4236dbbdf8e47cc158ec2131e687e9bcc28f84de168452edecfb3bf38f` | `71ee762d6d03a04876ec880dafbc20a7ba8e84be701e794c3dbe4f391387932d` |
| #2433 Default | `c8348311bf82fe3eac76652a4130d8bfc6592af5e9a9b6cd624e72c1115bae06` | `99a5de3a1c028d53d5205d870e6bfe4e7245fa8ca1857c9339a55715aed4a95e` |

The intake request SHA-256 is
`d001acfe3bc0a6aec7c22cb0d474d081917b2d275a1031abbb264c7dfee67265`.
Evidence is indexed at
`Accu64Validation/runs/60fdb5058b28be85528a2420ee49f7cfb4eda6dd1859e1fa066655419ba140ca/`.
[Fixture and decoder](../contention.md#one-cpu-mmio-probe-at-the-sp-dma-launch)

The integrated cold suite reproduced a common one-clock response shift.
At matched sampled openings, parked and active DPC_CLOCK read in 27 and
30 CPU clocks in suite order and 26 and 29 in an isolated direct boot.
MI_INTR read in 16 clocks for both arms in suite order and 15 in isolation.
The measured opening half-phase, RI, prime and release apertures matched.
The first timing difference was at the recorded closing half-phase.
PSC1 scores the exact matched live-minus-parked differences and retains
each absolute read in its scope packets.

## CPU, SP, DPC, AI and VI arbitration controls

The exact integrated cartridge has SHA-256
`9b9b67bb874b92ceb4b48754ca410a981f78b9473a3f4d0fa3a51b5eb285033f`.
It was built at `fad51908b59dabd30be832e79f987ae44d63485a`
on PI-qualified main `e46be41790874bcfdf9a2f65a5baaeefae3bd4df`
with SDK `e356bf3f56f7` and no exclusions. The
[scope and decoder descriptions](../contention.md#arbitration-history-and-sustained-request-controls)
give the fixture addresses and match rules. Both original-console
captures use direct SummerCart64 boot on NTSC with four neutral
ports and the Expansion Pak.

The earlier [SRC1 readied-row crossover](rdp-raster.md#src1-fixed-device-cpusp-row-crossover)
remains the fixed-demand, displaced-row qualification. The new
cartridge retains #1596 parameter `02` for SRC1 and #1434
parameter `38` for the independent DSA1 scanout-close control.
Both holdouts passed on the rebased cartridge. AQR1 uses #1434
parameter `3C`.

| Scope | Valid visits on each cold boot |
| --- | ---: |
| SPW1 | 176 |
| SPW2 | 192 |
| AQR1 | 252 |
| ZVB3 | 306 |
| MST1 | 120 |

### Previous reader before the CPU/SP race

SPW1 uses a CPU KSEG1 LD and an SP qword read in both reciprocal
orders. SPW2 gives each visit a mapped DPC NOP fetch as a third
reader while holding the qword and CPU/RSP race fixed. The
matched order comparison subtracts each order's own solo
before comparing across predecessor clients. The packet keeps
CPU return, SP idle and DPC terminal CURRENT separate. The
following SP release, actual CPU opening and stage publication
retain their own brackets.

Across the two boots and two reciprocal passes, the slot-92
opening spans +47…+52 Count from release. Every matched
predecessor and gap produces two extra SP BUSY polls over its
own solo, while the CPU stays within one Count of its solo.
At slot 94, the matching openings are +49…+53 Count, the CPU
takes +7…+9 Count over solo, and SP adds zero polls. Changing
the previous reader moves the CPU's joint-minus-solo contrast
by −1…+2 Count in these rebased captures. The SP contrast is
invariant. The common predecessor-to-release brackets span
23–30 Count short and 200–207 Count settled. The independent
slot-22 word is old for joint and new for solo at cut 92, and
new in both at cut 94. The measured boundaries leave shorter
idle gaps and internal grant times open.

### Audio reserve and visible-window phase

AQR1 compares an empty FIFO, one active PCM descriptor and
the same descriptor with a 256-byte successor queued. The
same-page and delayed-offer witnesses retain WIA1's original
demand and AI source. The public LEN steps are sampled on
separate visits. The decoder labels cohorts where the demand
apertures intersect and the independent LEN cuts also match.

The active descriptor reduces CPU time by 3–5 Count in 26
phase-matched early cohorts relative to the empty arm. Adding
the queued descriptor changes that CPU span by −1…+1 Count.
That range also holds in the nine early cohorts whose
independent length observations match. Both active modes see
496 bytes at +2,428…+2,430 Count after the offer and
488 at +2,555…+2,557 in each reciprocal pass and cold boot.
That bracket locates a change of the public LEN witness.
Individual AI fetch clocks and priority remain unresolved.

ZVB3 shifts both H_START endpoints by 32 screen-pixel units at
fixed X_SCALE, origin, programmed width and halfline. It compares
same-issue-age intervals against a settled closed window. The
packet retains the independent beam bracket and prior-field
prime dwell. Observable CPU delay establishes where contention
changes. FIFO occupancy and individual VI fetch grants remain
unresolved.

Each boot has 272 paced slots with common openings and
prime dwell. The ordinary window adds at least eight Count
in 47 and 48 slots, and the shifted window in 38 and 42.
Across both boots the ordinary-minus-closed range is
−1…+31 Count and the shifted-minus-closed range is −1…+28.
Shifted minus ordinary spans −31…+28 at the matched slots.

### Sustained register reads and RDRAM pressure

MST1 keeps the timed access at `0x801db104` and the autonomous
RSP offer at `0x75c`. The RSP transfers between DMEM and
`0x1bb340`. The CPU pressure load reads `0x1bbf30`, in the
same 2 KiB page as the DMA's last words. The RSP counts local
BUSY polls independently. The CPU retains the first opening, last
return and deadline slip. The
MMIO result is a comparison at this sustained cadence. The
earlier [PSR1](#psr1-cpu-register-access-across-sp-dma-return)
continues to cover one SP_STATUS read at a narrow return edge.

Every matched MI_INTR, SP_STATUS and parked DPC_CLOCK train
adds zero local BUSY polls. At 64 Count spacing, SP_STATUS
still takes +1…+4 Count summed over the CPU train with
DMA live, compared with its parked-SP control.

| Cadence | DMA direction | RDRAM minus register-only SP polls | Live minus parked CPU sum |
| ---: | --- | ---: | ---: |
| 24 Count | Incoming | +18 | +117…+135 Count |
| 24 Count | Outgoing | +21 | +127…+138 Count |
| 64 Count | Incoming | +11 | +65…+71 Count |
| 64 Count | Outgoing | +13 | +71…+81 Count |

The compact Default path completes #2433 in 171.6 ms from
guarded test begin through cleanup, including overlay load.
A separately reordered `500 2433 501` run passes the same score.

### Pinned replay comparisons

The reference lock is
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.
Ares returns zero extra SP polls in the MST1 RDRAM pressure
control and adds only 14–27 Count at the dense CPU cadence
and 8–10 at the spaced cadence. Its SPW1/SPW2 controls
complete but miss the extra SP polls and late CPU delay. Mupen stops before SP release in the three
RI-edge-anchored scopes. Both complete AQR1. Mupen takes
26 Count on the delayed CPU control. Both ZVB3 replays
complete all visits and miss the visible stall score.
Ares sees at most +3 Count and Mupen at most +1 in the
matched paced open-minus-closed comparisons.

The release ROM hash identifies the archive. It contains both
cold packets, the independent holdouts, exact native mailbox
ROMs, component identities, raw signed contrasts and all
physical calibration receipts.

Cold Default and warm ALL each completed 1,407 rows with
257 expected skips and zero changed verdicts against the
qualified PI main. The host suite completed 178 tests with
nine optional skips.

## MST2 and MST3 CPU load placement during SP DMA

Two independent direct NTSC SummerCart64 cold boots of ROM
`7d0e126a41c98f8acc25e9d71b9f5243b1da852e4b3561a99a77334c0de3361f`
completed 120 train and 210 single-read visits each, with all
payload, guard, cursor and IRQ checks passing. They also
repeated the 120-visit MST1 control. The full new scopes took
103.94–103.95 ms and 159.36–159.49 ms from guarded entry through
cleanup. [Fixture, addresses and decoder](../contention.md#uncached-cpu-load-placement-during-the-same-sp-transfer)

The two scored cold boots of
`7449407e7d8b412ab589b57f6448f822fa8c71f96de60d8c0756733b5886f7fc`
passed all three scopes. The compact #2433 Default case took
180.17–185.45 ms from guarded entry through cleanup, including
overlay load. A `500 2433 501` reordered run also passed.

The table uses the scored ROM. CPU numbers are sums of the twelve brackets with DMA
live minus the parked SP at the same address. SP numbers are
signed local BUSY poll counts minus the register-only CPU
visit in the same direction. Each entry uses matched RI strata,
release and first-read apertures within one reciprocal cohort.
There are eight comparisons per entry across both boots.

| CPU placement | 24 Count incoming | 24 Count outgoing | 64 Count incoming | 64 Count outgoing |
| --- | --- | --- | --- | --- |
| First page | +108…120 Count / +16 polls | +119…133 / +19 | +75…78 / +10 | +91…97 / +12 |
| Last page | +116…128 / +18 | +115…139 / +21 | +57…66 / +11 | +68…75 / +13 |
| Disjoint, same bank | +137…155 / +22 | +148…155 / +24 | +65…78 / +14 | +87…94 / +15 |
| Other bank | +79…95 / +12 | +91…113 / +16 | +60…65 / +6…7 | +70…75 / +10 |

In the dense train, the disjoint same-bank minus other-bank
interaction is +42…71 Count incoming and +40…61 outgoing.
The SP difference is +10 and +8 polls respectively. At the
spaced cadence the CPU interaction narrows to 0…+13 incoming
and +12…24 outgoing. The first bracket still grows by
+9…16 Count over its own parked control across placements and
cadences. The last bracket changes by at most one Count.
The positive other-bank residual establishes shared service
contention without repeatedly displacing the SP page. The
device change also permits a different turnaround cost, and the
read and BUSY brackets leave the internal grant and return
intervals unresolved.

At the single-read programmed +42 Count opening, the CPU
bracket matches its parked control at all four addresses and
the SP already takes one or two extra polls. At +48 the
CPU takes +10…16 Count, and at +56 it takes +15…20. At the
other-bank +56 opening the actual first stamp lies at
+59…62 Count relative to SP release. The parked read takes
17–18 Count and the live incoming and outgoing reads take
34 and 36. The +68 cut has two CPU timing groups. The packet
preserves their individual openings and signed results.

The ROM grades Count with separate absolute signed bands for
the four placements and both cadences, plus the stable dense
and spaced-outgoing same-bank interactions. The single-read
score uses a band per programmed cut and retains the raw phase.
Local SP polls and the exact span of the CPU stall inside a
bracket remain independent observations. The native ares
reference under lock `37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`
completed both scored mailbox images without a guard failure.
It shows zero extra SP polls and +14…28 Count in the dense
train over all placements. Its other-bank CPU delay at the
single +56 cut is +3…4 Count relative to parked. Both miss
the ROM's CPU timing bounds.

| Packet or image | SHA-256 |
| --- | --- |
| Cold A MST2 | `0a07d46a1530629cad19b20558092a65f4219b3fb3b36dbb801e953b420e3dfb` |
| Cold B MST2 | `974689c9f2120101fe30516f3e6fda0c5219581a6c0013ae612feb2a61d0ab83` |
| Cold A MST3 | `f6a34d9631ce8a86b6ed8c20625bd5d20bb779e06ca240b90c757f98efb36670` |
| Cold B MST3 | `1737e42e8684d533bedd29deb49fde113d73e475cfd7ebc87c8852240c3e5092` |
| Cold mailbox MST2 ROM | `031dbc13c8da5aba871827fd356b431f7f74357ef8d15cc80c92a3a8144e06bb` |
| Cold mailbox MST3 ROM | `9dabb9524af48498c8c5834fedee2508877b48686c9c8619702e4e829bdff69d` |

The ROM, ELF, both cold packets, unchanged MST1 controls,
decoder, native receipts and per-visit signed comparisons are
in `Accu64Validation/runs/7449407e7d8b412ab589b57f6448f822fa8c71f96de60d8c0756733b5886f7fc/`.
The same cartridge completed all 1,409 rows in cold Default and
warm ALL, with 257 expected skips per batch and zero changed
outcomes against qualified main `76dc7e14`. The host suite passed
178 cases with nine optional skips.

## MST6 first SP grants with one uncached CPU load

Two independent direct NTSC SummerCart64 cold boots with Expansion Pak
completed all 624 visits each. The scored mailbox ROM SHA-256 is
`a0c988192606b7535d06ad169678aece83168019018cbc985dc7933217302484`.
The raw packet hashes are
`9261b355421c53494c389b7dae506077e0f2648054010917ed13285f5553f2d6`
and `94d91bb32efd75b02ce9a2ca5b2db92e98c3a07faad2eb3d3d32fd41594a8f`.
Both retain the MST3 CPU load at `0x801db104` and SP offer at IMEM
`0x75c`. All payload, canary, terminal cursor, interrupt and ACK checks pass.

| Bytes and RDRAM base | +48 incoming | +48 outgoing | +56 incoming | +56 outgoing |
| --- | ---: | ---: | ---: | ---: |
| 128 at `1bb340` | +12 | +12…15 | +2 | +4 |
| 256 at `1bb340` | +10…12 | +12…15 | +16 | +18 |
| 2,048 at `1bb340` | +12…13 | +12…14 | +16 | +17…18 |
| 256 at `1bb7c0` | +4…8 | +8…10 | +15…16 | +17…18 |

Numbers are signed live-minus-parked Count for the LW of physical
`3ba730`. The columns give programmed ages from SP release. The
matched opening brackets span +49…54 and +59…62 respectively.
At programmed +42, every CPU contrast is zero and every live
descriptor takes one additional RSP BUSY poll over its register-only
twin. At +48 the 256-byte descriptor adds two more polls than the
128-byte descriptor after subtracting each dry twin, with a −2…0
Count CPU contrast. At +56 the same descriptor comparison adds
+14 Count in every reciprocal cohort and gives zero poll interaction.

Moving the 256-byte source to `1bb7c0` moves the first 2 KiB seam
to byte 64. Relative to the regular 256-byte source, this subtracts
2…8 Count at +48. At +56 the contrast is −1…0 Count and +2 polls.
The +68 reference retains individual openings for the two timing
groups of the 2,048-byte transfer. The exact grant acceptance
and CPU load-return edges remain unresolved within those brackets.

The sealed references use lock
`90c5cdd39ec8635958dda4c46409dedf5961bdad000c325bceb451571a5fc9d5`.
Ares completes all 624 visits and matches all 208 timing-cohort
openings against each console boot. On the regular 256-byte shape,
its signed CPU-delay errors are −15…−10 Count at +48 and −15…−13
at +56. Mupen reaches the same unsampled RI-edge setup condition
on the first visit of MST6 and the original MST3 mailbox.

The rebased integrated ROM passes cold Default and warm ALL with
1,411 rows and 257 expected skips per batch. The `500 2433 501`
replay and separate USB MST3 and MST6 runs pass. The host suite
ran 179 tests with ten optional skips. The archive is
`Accu64Validation/runs/a0c988192606b7535d06ad169678aece83168019018cbc985dc7933217302484/`.

[Fixture and decoder](../contention.md#first-sp-grant-and-the-short-transfer-boundary)

## PRD1 PI short final drain across a refresh edge

Two NTSC SummerCart64 ROM-direct boots of #2513 parameters 1 and 2
pass all 144 unprobed visits each. Two more boots with parameters 3
and 4 pass all 72 final-word visits each. The compact Default run
takes 80.542 ms from USB RUN to the test-end marker. On the same
build the unchanged PIB1 scope passes all 304 visits. The request
pins the cold Default baseline containing the passing #1599 row.
[Fixture and decoder](../memory.md#prd1-pi-short-final-drain-across-a-refresh-edge)

The two source starts are `0x1006c800` and `0x1006c9c0`. The
second crosses a page at `0x1006ca00`, 64 bytes after launch.
Both target physical RDRAM `0x1a6200`. The 1 KiB installed sampler
at `0x801ea000` offers WR_LEN at `0x801ea158`, polls MI.PI at
`0x801ea1a0`, and loads the final word at `0x801ea184` in the
separate publication visits.

For the 136-byte crossing, the two raw packets give these Count
envelopes across both BANK polarities and reciprocal orders. The
target refresh opportunity is derived from the retained RI read
brackets. Some BANK toggles first appear two or three nominal
periods after the anchor, so those rows use the projected bracket.

| Lead from BANK anchor | Next opportunity from offer | MI.PI from offer | MI.PI minus opportunity |
| ---: | ---: | ---: | ---: |
| 560 | 2381–2416 | 1319–1339 | −1095…−1044 |
| 1520 | 1421–1456 | 1319–1339 | −135…−84 |
| 1584 | 1359–1395 | 1319–1338 | −74…−22 |
| 1616 | 1327–1363 | 1319–1338 | −42…+10 |
| 1640 | 1301–1340 | 1348–1378 | +19…+72 |
| 1664 | 1279–1315 | 1329–1358 | +16…+72 |
| 1688 | 1254–1290 | 1319–1338 | +31…+83 |
| 1720 | 1221–1260 | 1319–1339 | +61…+115 |
| 1800 | 1141–1180 | 1319–1338 | +141…+195 |

At lead 1640 the crossing adds +9…+59 Count against the distant
136-byte control in matched visits. The simultaneously phased
128-byte crossing stays at 1241–1261 Count across the sweep.
The archived ares and Mupen stacks pass all 144 raw visits and
agree with the distant control. At 1640, their signed native minus
console intervals are −60…−11 and −54…−5 Count respectively
across the eight matches for direction, BANK, overlapping edge
bracket and Count phase on each engine. Both show a later MI
bracket at lead 1664. The archive includes each signed pair and
the same-page controls.

At lead 1616 the separate LW visitors bracket final-word visibility
with last-old openings of 1314–1315 Count and first-new closes of
1351–1352. At 1640 those endpoints range from 1299–1314 and
1375–1384. At 1664 the earliest read already sees the new value,
with a close of 1351–1359 Count. No read returns mixed halfwords.
The final-word and IRQ apertures overlap and leave their precise
ordering unresolved.

| Parameter | Raw packet SHA-256 |
| ---: | --- |
| 1 | `dcc75e3154623cd1c2d68b83fb9e6838d7f0ebe52276161cea0aeb9e93e58382` |
| 2 | `84150aa542e074ec81cb18490726697e78fcaa225c69a252be5b8f9281be6ea9` |
| 3 | `2af0408ac83f4c0480db582639ea7a9b8000cc99c93e6acef833964c1b0c13e2` |
| 4 | `4f7c83015b9dc9e29ff5cefff9366b3d4f61c796d6438f3249abe497cbf79adf` |

The archive is indexed by parameter 1 ROM SHA-256
`a2feb3e2243e2ca9d1d8a23f90c30d7ca32e3453e377171bb8c7933868c38143`.
It includes the addressed request
`0814912177d47f790a27200c6692b751a5cae5b3648f325ccc6aafd4db53c32a`,
the compact capture, the same-build PIB1 holdout and native receipts.

### PRD1 paired loads across refresh release

Two independent direct SummerCart64 NTSC Expansion Pak boots pass all
780 visits on #2513 parameters 5 and 6. Each boot includes 252 sets of
three independent load visits and 12 pairs with no load. The table
gives the dependent LW bracket in Count for selected gates from both
boots. Both guard loads return the poison in every visit.

| BANK lead | Tap age | 128 bytes, +132 | 136 bytes, +132 | 136 bytes, +140 | Final-word read after 136 bytes |
| ---: | ---: | ---: | ---: | ---: | --- |
| 1,616 | 1,312 | 18 | 18 | 18 | Old |
| 1,616 | 1,328 | 17–18 | 18 | 18 | New |
| 1,616 | 1,352 | 38–49 | 37–48 | 39–49 | New |
| 1,640 | 1,328 | 37–48 | 44–53 | 41–51 | New |
| 1,664 | 1,268 | 17–18 | 17–18 | 17–18 | Old |
| 1,664 | 1,296 | 45–54 | 56–60 | 51–59 | New |
| 1,664 | 1,312 | 30–41 | 36–46 | 37–44 | New |
| 1,664 | 1,392 | 18 | 18 | 18 | New |

At lead 1,664 the first sampled delay and first new final-word read
coincide within each visit schedule, at a programmed tap from 1,288
to 1,296. The short transfer has already signaled MI.PI before any
tap, yet its +132 load enters a similar wait. The 136-byte +140 load
also waits without a write to that word. Both controls show that a
load on the DMA destination row can wait regardless of whether the
PI is still active or the word is changing. At lead 1,616 the final
word first appears at tap 1,316 with a brief delay, followed by an
18-Count new-word read at tap 1,328. Refresh-sized waits begin later
in that schedule. The sampled intervals give no exact grant order.

Around onset, the measured opening relative to the BANK sample can
be the same for a fast or delayed read. For example, the scouts
recorded both outcomes at lead 1,664 and tap 1,288. The guest scores
separate early, delayed and late gates. The four-Count sweep retains
the transition apertures and original Count stamps for analysis.

A later PTM1 qualification reproduced a 35-Count load at lead 1,640
and tap 1,328 on the short-transfer guard, including on the pre-change
ROM. The miss used a later launch relative to the BANK stamp and the
guard still contained poison. The short arm now scores four Count
earlier at tap 1,324 under the existing 36–58 Count bound. The two
136-byte arms still score at 1,328. Both tap ages remain in the sweep.
[Matched captures](#ptm1-wr_len-phase-and-cartridge-page-controls)

Pinned Ares `84c21368` and Mupen `04b9a397` both return the old +132
word at lead 1,664 and taps 1,296 and 1,312 in all eight paired visits.
At 1,312 their final-word loads take 41–55 and 35–48 Count respectively.
The original console returns the new word in all eight matching visits.
Both emulators thus reproduce a long CPU load at 1,312 while delaying
visibility of the PI word. Replays of the four original PRD1 ROMs
also reproduce the archived measurements. At lead 1,640 their raw
136-byte MI windows are 1,318–1,337 and 1,320–1,344 Count respectively,
against 1,348–1,378 in the original console packets.

The original-console holdouts for parameters 1–4 pass with identical
payload and guards in all 432 scheduled visits. PIB1 #1599 passes all
304 visits. The compact Default warm USB dispatch passes in 79.260 ms.

| Parameter | Raw packet SHA-256 |
| ---: | --- |
| 5 | `6f129d036d5337e62fd84133d8c7d5f430d4ea8cb41775704615d5d533f0d315` |
| 6 | `b1b29f2da14a6b2f159b62e4d898010397e4ee65b9b947e33eaeb254de342a90` |

The archived scope ROMs and captured evidence are indexed by the
unselected ROM SHA-256
`df4b859dad4bc856e0e7f7238f160693bb6440d6d0ec618e0d0f10fbefc200cf`
in `Accu64Validation/runs/`.

### PRA1 dependent guard-load admission

#2513 parameters d and e passed 1,024 visits each on independent
original NTSC Expansion Pak boots. Both BANK polarities run in both
orders on each boot. The guarded DPC origin fixes the launch phase
at zero, with the offer opening 1,664–1,668 Count after the closing
BANK stamp. The guard opens at the exact scheduled CPU clock from
that stamp's Count tick. WR_LEN and the dependent LW use the original
PRD1 addresses, `0x801ea158` and `0x801ea184`. Cause.IP2 is already set
at the short-transfer guard opening. The untouched guard words keep
their poison, and the DMA cursor, payload, and ACK checks pass.

The table gives cold return durations in CPU clocks, measured from
the pre-LW stamp through the stamp after the dependent use. Both
parked arms use the same individual addresses as their DMA partners.

| Target in CPU clocks | 128 B, +132 | Parked, +132 | 136 B, +140 | Parked, +140 |
| ---: | ---: | ---: | ---: | ---: |
| 5,856 | 35–36 | 43–44 | 35–36 | 43–44 |
| 5,968 | 59–73 | 67–83 | 72–91 | 68–83 |
| 6,080 | 35–36 | 43–44 | 35–36 | 43–44 |

The two additional BANK samples narrow some projections by up to
four Count. The remaining per-visit intervals span 29–35 Count. A
common-period fit places the last fast and first stalled samples
around five to six Count before its BANK midpoint, with an
admissible intercept width of about 15.3 Count. In the fitted range
from two Count before to three Count after that midpoint, the
136-byte guards return about 116–121 CPU clocks after the midpoint,
the parked guards about 113–115, and the completed short-transfer
guards about 105–110. Cause.IP2 was still clear at the long-transfer
opening in those samples. The precise service onset remains
unresolved within the BANK brackets. The ROM grades only the early
and late fast bands and the settled stalled target.

Compact #2865 passed all 24 visits in 47.197 ms on its first
dispatch and 32.953 ms warm. The warm parameter e sweep and the
retained PRD1, PTM1, PTB1, and PIB1 controls passed. Exact ROMs,
packets, and the fitted comparison are in the TAS-Mini archive
`Accu64Validation/runs/pi-refresh-guard-admission-f2be0eb68a68`.

[Fixture and decoder](../memory.md#pra1-dependent-guard-load-admission-across-refresh)

### PGW1 compensated PI tail and guard return

Four independent NTSC direct SummerCart64 boots passed each of the
960-visit sweeps on #2513 parameters 0xf through 0x12. The first two
use stopped VI and the next two use enabled VI with closed H_START
and an empty V window. Each capture has 400 paired contrasts with
overlapping RI-relative guard openings and launch brackets. The
WR_LEN slot and guard opening use the same DPC-relative residue.
The guard is eight bytes beyond the largest DMA at physical
`0x1a6308`. All payload, cursor, poison, and ACK witnesses pass.

At the held target of 5,968 CPU clocks and nominal launch skew zero,
the PI tail adds the following clocks to its same-launch 128-byte-only
control. Each band is formed from signed matched pairs within that
video state.

| Tail bytes | VI stopped | Empty V and closed H |
| ---: | ---: | ---: |
| 8 | +7…+20 | +7…+26 |
| 16 | +7…+27 | −4…+20 |
| 32 | +2…+25 | +2…+14 |
| 64 | 0…+30 | 0…+24 |
| 128 | +18…+31 | +18…+30 |

For the 128-byte tail the paired opening changes by −4…+2 clocks
relative to the anchor's closing tick. The return shifts +18…+33
clocks stopped and +20…+30 empty V. All active tails have Cause.IP2
clear at that opening. The independent full-tail Cause cut is
3…22 Count later with VI stopped and 3…23 later with empty V
after subtracting the actual launch shift from the early control.
This delay is also present with the CPU guard removed. The shorter
tail differences overlap and the exact PI grant remains unresolved.

At +24 Count launch skew, the 128-byte tail contrast falls to
−9…+11 clocks stopped and −15…+9 empty V. In both configurations
the full-tail Cause-only contrast falls inside −8…+10 Count.
At the settled guard cut the tail and 128-byte-only arms take 36
clocks and the parked arm takes 44.

The ROM scores the full-tail held and later launch comparisons,
the separate Cause control, and the settled reads. The compact
#2865 path adds 72 visits to the original 24 PRA1 visits.
The compact row passes in 86.816 ms on the first warm dispatch
and 71.501 ms after the holdouts. All 13 warm dispatches pass,
including the PRA1, PRD1, PTM1, PTB1, PIB1 and PBI1 controls.
The addressed request SHA-256 is
`7eaca593213cb3afcb5cd64e7f4deae0fd3ace2afc834e7b0fea16ee8650a7bb`.
The ROMs, raw packets, signed per-visit comparisons and controls
are in `Accu64Validation/runs/pi-writer-guard-release-7eaca593213c/`.

[Fixture and decoder](../memory.md#pgw1-compensated-pi-tail-versus-a-dependent-guard-load)

### PTM1 isolated PI completion samples

Two independent original NTSC Expansion Pak cold boots passed all
1,428 visits each in #2513 parameters 7 and 8. Both measured launch
residue 0 from a quiet DPC Count origin. The bracket from the
pre-WR_LEN opening stamp to the post-SYNC stamp was one Count.
Each actual opening was 0–4 Count after its programmed BANK lead
from the closing RI anchor stamp. All three-port sets shared
overlapping RI launch and refresh brackets.

The entries below are CPU clocks from the WR_LEN opening stamp.
They apply to both BANK polarities and all three tested leads
for the 128-byte transfer. Every sample at 2,560 clocks in the
136-byte holdout was clear and every sample at 2,896 was set.

| Register | Last clear opening | Clear return | First set opening | Set return |
| --- | ---: | ---: | ---: | ---: |
| PI_STATUS | 2,491 | 2,516 | 2,492 | 2,517 |
| MI_INTR | 2,498 | 2,513 | 2,499 | 2,514 |
| CP0 Cause.IP2 | 2,510 | 2,514 | 2,511 | 2,515 |

The first set PI_STATUS cut opens seven clocks before the MI_INTR
cut and returns three clocks later. The calibrated limits apply
to these specific instruction paths. The return brackets leave
the device retirement and internal sampling instants unresolved.

Default #2862 passed in 44.836 ms on its first menu dispatch and
32.731 ms warm between the test markers. The compact packets retain
the same DPC phase and matched RI brackets along with the three
one-clock completion cuts. PRD1 Default and parameters 1, 5 and 6,
PIB1 #1599, and PDC1 #2683 parameter 7 also passed.
The TAS-Mini archive
`Accu64Validation/runs/pi-raw-mi-terminal-sample-6d94a9993d4b`
retains the exact ROMs, raw packets, qualification and rebuild records.

[Fixture and decoder](../memory.md#ptm1-isolated-pi-completion-samples)

### PTM1 WR_LEN phase and cartridge page controls

#2513 parameters 9 and a passed 1,326 visits each on independent
original NTSC Expansion Pak cold boots. Each boot ran both traversal
orders at one RI BANK polarity. The DPC origin and three Count stamps
verified all six WR_LEN launch residues. The actual opening was
385–388 Count after the closing RI BANK stamp and every isolated read
returned more than 100 Count before the projected next refresh bracket.
VI was stopped and the PI domain and destination matched the earlier
PTM1 captures. The ROM verdict covers the three observer values,
terminal state, payload, guards and ACK.

These are first-set openings in CPU clocks from the WR_LEN opening
stamp. The immediately preceding opening was clear in each cell on
both boots.

| WR_LEN residue | Crossed PI_STATUS | Crossed MI | Crossed Cause | Single PI_STATUS | Single MI | Single Cause |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 and 3 | 2,492 | 2,499 | 2,511 | 2,373 | 2,381 | 2,393 |
| 1 and 4 | 2,492 | 2,500 | 2,512 | 2,374 | 2,381 | 2,393 |
| 2 and 5 | 2,491 | 2,499 | 2,511 | 2,373 | 2,380 | 2,392 |

The launch sweep moves each register's cut by one CPU clock within
each page placement. The matched single-page source moves the cuts
118–119 CPU clocks earlier. PPR1's page-open estimate is 121.5 CPU
clocks. Cause.IP2 for 256 bytes at residue zero was clear at 4,757 and
set at 4,758, with respective returns at 4,761 and 4,762. The packet
retains the measured opening and return of every read. These cuts
locate visible bit changes for those read paths. Internal PI retirement
remains unresolved.

The TAS-Mini archive
`Accu64Validation/runs/pi-terminal-launch-phase-d54543aa7448`
retains the exact ROMs, raw packets, and scoped receipts.

[Fixture and decoder](../memory.md#ptm1-isolated-pi-completion-samples)

### MIE1 MI interrupt sample edges

[#4095–#4097 MIE1](../memory.md#mie1-mi-interrupt-samples-with-independent-source-controls)
use ordinary direct boot on the original NTSC console. The
reciprocal traversals cover 288 PI value visits, 264 MI return
timing visits, and 288 SP value visits in each order. The
Default selections retain 108, 120, and 108 visits.
The compact guest captures took 50.393 ms, 53.318 ms, and
51.111 ms respectively. The three Default menu preflights
passed in 94.517 ms, 109.811 ms, and 107.584 ms.

The copied PTM1 worker uses the quiet DPC Count origin and
an independently matched RI BANK bracket at the offer. The
quiet VI, opening, closing, both Count halves, payload,
pending, and ACK checks apply to the compact paths as well.
All offers occur 385–388 Count after the closing BANK stamp.
Even the latest PI sample closes at least 1,299 Count before
the earliest projected next edge.
The SP control uses the same CPU offer and observer PCs
with a separate RSP program that runs 128 NOPs and BREAK.

| CPU offer residue | PI_STATUS first set | MI.PI first set | SP_STATUS first set | MI.SP first set |
| --- | ---: | ---: | ---: | ---: |
| 0 and 3 | 2492 | 2499 | 195 | 203 |
| 1 and 4 | 2492 | 2500 | 196 | 203 |
| 2 and 5 | 2491 | 2499 | 195 | 202 |

The preceding CPU-clock opening is clear at every cut.
These values give the opening relative to the Count stamp
before the offer. The status and MI samples are obtained
on different transfers or RSP launches. Both MI registers
take 14 / 14 / 13 clocks by read issue residue with the
independent instruction, and one more with the immediate
consumer. The timings repeat before and after the PI
completion change, including the two clear/set neighbors.
The BANK-age reference is bounded. The read spans and
first-visible cuts are exact for the qualified fixtures.
The individual SysAD data and handback clocks remain
outside these observations.

The C-scorer replay rejects a one-clock shift in either
direction in six of six boundary visits for each value
observer and both sweep sizes. The full timing row rejects
an extra MI_INTR clock in 132 of 132 MI_INTR visits and
a missing use delay in 132 of 132 dependent
visits. The compact row rejects the same timing changes
in 60 of 60 visits each. Shifting the MI.PI value alone
leaves the independent timing verdict passing.

On the same PI ROM, ares a962 takes the sampled PI_STATUS
cut one or two clocks early and MI.PI three clocks late.
All 264 paired MI timing observations still agree with hardware.
Replay of the a962 PI mismatch rejects 18 late MI values and
eight early PI_STATUS values per full traversal. Default
retains 12 and eight of those rejecting visits. The wider
SP scout locates the native HALT/BROKE cut three clocks late
and the MI.SP cut six clocks late at every phase. The final
SP ROM rejects 18 and 36 corresponding late values per full
traversal.

The existing #2862, #2864, #2683, and #2866 controls passed
on the same console build. The 104 overlapping archived #2862
results match all scored values and payload guards. One unscored
late PI_STATUS span near the next BANK edge differs by three
clocks between the archived menu capture and this cold scope.
Exact ROMs, raw packets and scorer replays are in
`Accu64Validation/runs/mi-intr-sample-edge-e063de1a4ed7-scoped/`.

### PTM1 cartridge page and buffer coincidence

Both original NTSC Expansion Pak cold boots passed all 648 visits in
#2513 parameters b and c. Each checks both traversal orders with one
RI BANK polarity. The guarded DPC Count origin and pre-WR_LEN stamps
verify launch residues 0, 1, and 2. The launch follows the closing RI
BANK stamp by 385–388 Count, and all Cause reads return more than
160 Count before the projected next refresh bracket. The sampler,
stopped VI, PI domain, destination, and data guards match the
preceding 256-byte PTM1 control.

First-set Cause openings are in CPU clocks from the WR_LEN opening.
The immediately preceding opening was clear in each cell.

| WR_LEN residue | Aligned | Cross at byte 192 | Cross at byte 128 | Cross at byte 64 |
| --- | ---: | ---: | ---: | ---: |
| 0 | 4,640 | 4,758 | 4,761 | 4,758 |
| 1 | 4,640 | 4,759 | 4,762 | 4,759 |
| 2 | 4,639 | 4,758 | 4,761 | 4,758 |

Both mid-buffer crossings move the cut by 118–119 CPU clocks from
the aligned control. The crossing at byte 128 adds a further three
CPU clocks at each phase, equivalent to two RCP clocks. This
comparison holds transfer length and destination fixed. Each Cause
read returns four clocks after its opening. The cuts describe visible
Cause.IP2 timing for this instruction path. Internal PI completion
remains unresolved.

Compact #2862 passed all 128 visits on first and warm dispatches in
79.439 ms and 66.348 ms between test markers. The warm parameter c
replay and the shared PTB1 Default and reciprocal profiles also passed.
The long PPR1 control passed its existing page-open and row checks.

The TAS-Mini archive
`Accu64Validation/runs/pi-page-buffer-coincidence-8d259d0fabda`
contains the exact ROMs, raw packets, warm preflight, and the pinned
prior emulator comparison.

[Fixture and decoder](../memory.md#ptm1-isolated-pi-completion-samples)

### PTB1 PI terminal destination prime

[#2864](../memory.md#ptb1-pi-completion-after-a-destination-row-prime)
holds the 128-byte cartridge page crossing, WR_LEN residue and 1,664-Count
RI BANK lead from PTM1. The two primes read `0x1a62dc` and `0x1a72dc`
immediately before the phase gate, with the original destination at
`0x1a6200`. A register sham occupies the same prime instruction slot.
Two direct SummerCart64 cold boots completed 972 visits each with zero
flags. Both BANK polarities and both visit directions were checked
independently on each boot.

| Observer | Sham clear → set | Destination row clear → set | Other row clear → set | Other minus destination first set |
| --- | ---: | ---: | ---: | ---: |
| PI_STATUS | 2491 → 2492 | 2483 → 2484 | 2491 → 2492 | +8 |
| Raw MI_INTR | 2498 → 2499 | 2491 → 2492 | 2498 → 2499 | +7 |
| Cause.IP2 | 2510 → 2511 | 2503 → 2504 | 2510 → 2511 | +7 |

The offsets are CPU clocks from the pre-WR_LEN stamp to the
pre-observation stamp. The corresponding instructions each follow
their stamp by one CPU clock. First-positive returns for the
destination-row arm were 2510, 2507 and 2508 CPU clocks for PI_STATUS,
MI_INTR and Cause.IP2. Both controls returned at 2517, 2514 and 2515.
The observed 7–8-clock advance is
consistent with the size of a five-RCP-clock row turn reaching the
terminal samples at this launch residue. The observations leave the
internal grant, data publication and interrupt-sampling instants
unresolved.

The two RAM reads target the same low 12 address bits within base
RDRAM. Both prime words come from checked guard locations. The
sampler records their return apertures and checks the complete
received payload, neighboring guards and ACK after each visit.

Compact Default ran 72 visits in 63.828 ms on first dispatch and
51.095 ms after the PI controls, measured from test begin to test end.
PTM1 #2862 and #2513 parameter 7, PRD1 Default and parameter 5,
PIB1 #1599 and PDC1 #2683 parameter 7 passed on the same boot.
The exact ROMs, raw packets, phase-matched edge table and receipts are
under `Accu64Validation/runs/pi-terminal-bank-prime-4207d816c118/`.

### RGC1 reciprocal SP DMA and DPC END spacing

[RGC1](../contention.md#reciprocal-sp-dma-and-dpc-end-spacing)
passed both 1,998-visit core orders on independent original NTSC
SummerCart64 boots with an Expansion Pak. Each geometry order
passed 1,020 visits and each CPU SP_STATUS treatment order passed
1,680. Every matched cell reproduced its local values, CPU access
clocks, actual release phase and terminal BREAK bracket across
the two cold orders. VI was stopped, refresh remained enabled
and the CPU only read Cause during the quiet completion window.

At a one-slot nominal separation, an SP-first visit moved the
second DPC CURRENT bracket 10–12 slots later than its independent
control. The reciprocal visit moved the incoming SP head and
BUSY drain by the same amount. The first client's data bracket
stayed in its solo window. The second client's displacement was
8–10 slots at two and three slots of separation, 7–9 at four,
and 3–5 at eight. At sixteen slots the solo and paired effect
brackets overlapped. These are nominal RSP instruction slots,
with the unobserved command sites omitted from the tap sweep.
The first local BUSY and DPC_END publication brackets stayed
the same at the short gaps. The brackets leave room for either
zero or one additional slot in the apparent onset. The terminal
BREAK brackets intersected for the tapped and untapped core
visits. That comparison has a seven-Count aperture. Page and
length change the observed data delay, and the local publication
sampling leaves the command initiation interval unresolved.

At two slots of separation, moving the DPC list to the
Expansion Pak device preserved a later CURRENT bracket in the
SP-first order. The two descriptor directions and lengths
also changed the observed drain or CURRENT intervals. The CPU
treatment 163 clocks after the release stamp took 32 clocks
with both clients and 28 parked. At the 157-clock opening in
the DPC-first order, the CPU read took 28 clocks in both cases,
but adding it moved the local SP BUSY drain from (24,26] to
(16,18] slots and DPC CURRENT from (14,16] to (28,30] slots.
The CPU probe therefore gets its own treatment and the quiet
scope supplies the two-command baseline.

The 56-visit compact case passed on a separate cold boot and
in three warm dispatches taking 50.3–63.1 ms from USB dispatch
to test end. PSC1 #2433 parameters C and D and the original
PSR1 parameter 7 passed in the same warm run.

The sealed ares `22f93c391549` and Mupen core `bd458d28da30`
published all 1,998 core visits and failed the local progress
score. With SP first at a one-slot separation, their DPC CURRENT
brackets were (22,23] and (21,22] slots, respectively. Their
isolated brackets were both (22,23], while the original console
moved from (15,16] to (26,27].

The scoped ROM SHA-256 is
`e713313a0eee9c9e4bbb2eab11e3440e9a34b48732f0856ea4f960af02bdb276`.
The archive under that hash in `Accu64Validation/runs/` retains
the ROMs, raw packets, reciprocal comparisons and addressed request
SHA-256
`7b1ce322733233d538fca5a59ef3793c949ed42d3ee37ecc84bc962b7b9a7910`.

#### CPU SP_STATUS opening crossover

Parameters 7 and 8 passed 2,128 visits each on separate direct
SummerCart64 boots in reciprocal order. The release phase, RI
snapshots, CPU openings and responses, and all local taps agreed
by matched cell. The 1,680-visit parameters 5 and 6 passed their
strengthened intermediate checks in a reordered warm run with
PSC1 C/D and PSR1 7. The 104-visit compact row passed in 70.7 ms
cold and 70.8–74.0 ms warm, measured from USB dispatch to test end.
The full sweeps took 597–599 ms in the guest.

The DPC-first, two-client visits give these brackets in nominal
RSP slots from each sampled device's offer. Each register has its
own visit. The BUSY drain uses a coarser terminal grid than the
original CPU treatment.

| CPU opening | Treatment | BUSY rise | BUSY drain | CURRENT advance | END publication |
| --- | --- | --- | --- | --- | --- |
| 157–163 | Quiet | (−1,1] | (24,28] | (14,16] | (−1,1] |
| 157–158 | SP_STATUS | (−1,1] | (16,18] | (28,30] | (−1,1] |
| 159–161, 163 | SP_STATUS | (−1,1] | (24,28] | (14,16] | (−1,1] |
| 162 | SP_STATUS | (−1,1] | (24,28] | (16,18] | (−1,1] |

At the 157–158 CPU-clock openings, MMIO minus quiet is bounded by
−12 to −6 slots for BUSY drain and +12 to +16 for CURRENT. Local
END and BUSY rise retain their original brackets. This places the
resolved change after public acceptance and leaves the internal
grant and CPU sample clocks unresolved. The stronger guest score
checks the phase, public effects, and CPU return separately.

The archive is indexed by the parameter 7 ROM SHA-256
`32e24862388ecdf25bdf9bdfb1bd9122a06130c947973d00b8f207a1bf27299f`
in `Accu64Validation/runs/`. It retains the two scored cold packets,
calibration packets, and warm and compact receipts for request SHA-256
`fcda037f3cf9a8a1bf223f84297558b9d08f00f6d2cdc8325af52024cf20a8b1`.

## CSP1 CPU demand and queued SP follower

Two independent NTSC Expansion Pak cold boots in SummerCart64 direct mode
passed all 1,296 #4023 visits. Parameters 1 and 2 had identical schedule
sets, with reciprocal case order. Each pass includes 48 early checkpoints
with FULL asserted and both local words old, and 48 late checkpoints
with FULL clear and both tagged words visible. The compact mailbox
passed its 36 visits, and the unselected ROM's Default preflight
returned MATCH in 67.2 ms from USB RUN to test end. The stock RI
refresh configuration, with BANK
masked out, was `0x007e3634` in both captures. VI was stopped with
`H_START=0` and `V_START=0x03ff0000`. The CPU access was installed at
`0x80216208`, with RSP RD_LEN at IMEM `0x634` and the local tap at
`0xac4`.

| #4023 scope | ROM SHA-256 | Packet SHA-256 |
| --- | --- | --- |
| Forward | `b7be036267c27648fb80c786ad98eb165b0d493e37306ddcfa6b2375b3cacbec` | `e565d5548bafc707ab47fe83a48f757db14c9ac4ec4da0c3155e3195ff732f59` |
| Reverse | `bb68aba72bff0fb4b9d133719f0f55728856e1a0a0571a3ebec9454081499288` | `913a25345675c91ac66d7095246094eac6d9cd7fb7107e85a4588ccb373e6d3e` |
| Compact | `670e78700df1065cb3e974daae4b0203189be871e150cb80861f111a66326691` | `de1c31c54422a24d7e91deb045e0b530161fbf1187b58748df0664d2ec2f0190` |

The dry issue-to-consume floor was 1–2 Count. The live read/read
visits used 27–40 Count forward and 28–40 Count reverse. There were 50
forward and 52 reverse visits with an old follower word whose earliest
possible sample was already 6–64 Count after the CPU close. For
example, at CPU age 155 and RSP offer wait 74 on the first same-row
placement and opening phase 0, both boots bracketed the CPU operation
with issue and dependent close stamps at +159 and +197 Count. The
tap at wait 7 saw FULL and both old words, with a FULL sample bounded
by +191 to +557 Count. At wait 19, FULL had cleared while both words
were old. Even the earliest possible follower observation at that
cut was +219 Count. The separate status-marker visits leave the
upper bound at the queued cut open across the CPU close, so simultaneous
eligibility for first service remains unclassified.

The conflicting-row CPU-first controls put the CPU-word probe at
21–22 Count and the SP-word probe at 17–18. The SP-first controls
put the SP-word probe at 22 Count. The CPU-word probe was 18 in the
forward controls and reached 36 in reverse. The active probes could
match a known-order signature, but their service-to-probe ages were
intervals and the calibrated bands overlapped in the captures. The
tagged write returned the old word in all 24 active comparisons
per boot. The forced CPU-first and SP-first write controls returned
old and new respectively. That result establishes visibility in the
write direction. First RDRAM service in the read/read competition
remains unclassified. The mapped-DPC extension was conditional on
resolving that order.

The #2433/B MST6 and #1507/50 RHG1 holdouts passed 624 and 1,152
visits. The pinned ares executable
`56d0453e5839ee0d87f7e00b50f76f6812b56c87735f595f70ed95d38d5e1c36`
passed both scopes. Its matched schedule CPU intervals differ by
−10 to +37 Count and 68 forward and 69 reverse local tuples differ
among 288 active read/read visits. The pinned Mupen64Plus core
`049853d102da00754caf6e3ba1946d01a5f3d740177250b37fa2eded3178cdce`
returned the incumbent's final cursor `0x1d1800` instead of the
follower's terminal `0x1d02c8` in the first donor visit, even though
the follower data was present. The host suite ran 478 tests with
42 optional skips.

The exact ROMs, original packets, signed apertures, holdout receipts
and emulator identities are in
`Accu64Validation/runs/rdram-cpu-sp-both-pending-b4e73094ed25-scoped/`.
[Fixture and scope selectors](../contention.md#cpu-demand-behind-a-tagged-sp-dma).

## CSC1 calibrated CPU and SP read visibility

#4039 passes all 1,296 visits on each of two reciprocal direct
SummerCart64 NTSC Expansion Pak cold boots. The compact
scope passes all 144 visits. The unselected cartridge reports
compact Default MATCH in 93.659 ms from USB dispatch to test
end. The unchanged #4023/1 holdout passes all 1,296 visits.

#4039 runs a separate 1,024-byte tagged owner at `0x1d1000`
and retains #4023's CPU and follower words on pages `0x1d0000`
and `0x1d0800`. The CPU worker is copied to `0x80216000`.
Its release, dependent LW and independent probe are at
`0x80216234`, `0x80216264` and `0x80216334`. The RSP's
RD_LEN is at `0x5f8`, the three local samples at
`0x998` through `0x9a0`, and its retirement marker at
`0x9c0`. The guarded DPC origin sets opening phase 0 or 2.
The reciprocal boot exchanges the phase assignment for each
page placement. Both use stock refresh, a rising BANK bracket,
and stopped VI with V_CURRENT zero.

With programmed CPU age +36 and RSP wait 22, the CPU observes
new data at +68 Count. The later FULL sample still sees the
follower queued in a +85 to +111 aperture. The lower endpoint
comes from the minimum scalar instruction path and the upper
endpoint from the sticky Cause marker. The minimum separation
from CPU use is 17 Count. With CPU age +87 and RSP wait 14,
a FULL sample has already returned one and its sticky marker
is visible before the +92 LW. This second order does not expose
whether the follower stays queued through CPU ingress.

The after-marker bounds for the independent live taps are 21–60
Count wide. Two-sided Cause edges within those visits are 5–36
Count wide. Both clocks are retained. Parked and owner-only
visits before and after each sample calibrate how much the
adjacent marker moves the observed latch edge. Across 336
matched marker-free pairs per boot, neither the dependent CPU
time nor the sampled local word changes. A BUSY-clear observer
reads the completed follower tag before setting its separate
retirement marker. Phase, early occupied and late published
witnesses are scored in Default as well as in the extended runs.

Of 128 live page-probe visits per boot, 96 have controls of
both known orders at overlapping absolute and conservative
post-retirement probe ages. The other 32 use a marker-free
probe path and leave retirement age open in that visit. On
the conflicting pages the CPU-first CPU-word probe takes
21–22 Count and its SP-word probe takes 17–18 Count. SP-first
reverses those bands. The same-page controls both span
17–18 Count. At the matched cuts 54 probe comparisons have
disjoint control bands, and 48 match one of those bands.
These are row-history signatures. CPU ingress and next service
remain unresolved.
The mapped-DPC extension remains conditional on a witness
that can establish that order.

Pinned Ares passes both CSC1 scopes. Its sampled FULL, tail and
tag values differ in 16 of 672 live local visits per boot. It
assigns the same page signature in 41 of the 48 console-classified
cuts per boot. Pinned Mupen64Plus completes every visit and fails the
cursor or early queue/tag checks in 496 visits per selector.
It differs in 144 of 672 live local values per boot. The exact
same-ROM comparisons and component hashes are retained.

The archive
`Accu64Validation/runs/csp1-calibrated-read-order-ef91b6776b37-scoped/`
contains the ROMs, both raw packets, compact and parent holdouts,
signed comparisons and native lock. The addressed request
SHA-256 is `a3e62c39e6dc86f7d7e0106d70df36db097832a2d080008f8c9fcde62017a0e7`.
[Fixture, scope selectors and decoder](../contention.md#calibrated-cpu-and-sp-read-visibility).

## CBS1 early DPC command and a pending cartridge reply

#4032 parameters `01` and `02` passed 584/584 visits on two
independent direct SummerCart64 NTSC Expansion Pak cold boots.
Each boot contains both visit orders. Reversing the starting order
crosses the two guarded release phases with the same case sequence.
The compact Default row returned MATCH in 56.637 ms from USB
dispatch to test end. The DBR1 #4021 and CBA1 #4022 Default
holdouts matched on the same candidate.
[Fixture and address layout](../contention.md#early-command-visibility-and-a-pending-cartridge-reply)

The CPU worker at `0x801a8000` brackets a rising RI BANK edge in
30–33 Count. Automatic refresh stays enabled. Its clear-HALT
bracket spans +250…+287 Count relative to that edge bracket.
The release, posted store and dependent read instructions are at
`0x801a8214`, `0x801a8298` and `0x801a82a4`. The RSP's fixed
offer, tap and BREAK are at IMEM offsets `0x698`, `0x6a8` and
`0x6b4`. Both full orders and the compact row use those paths.

### CPU END during autonomous PI service

The PI offer at release +68…71 Count starts an eight-byte read.
PI_STATUS returns DMA_BUSY at the independent +96…111 aperture,
and the destination still has its old tag in the +96…116 Count
data visits. At the graded early cut the CPU issues empty DPC_END
at +133…135. The independent RSP tap sees the changed END
and BREAK is visible before the CPU's +164…179 PI_STATUS read.
That read still shows DMA_BUSY. These observations repeat in all
eight active early cases across the two boots and both LAT settings.
The eight shams keep the old END and still see DMA_BUSY. The
+168…170 CPU command also precedes the busy read at +201…216
in all eight later active visits. Those later cuts are diagnostic.

The subsequent PI observations separate destination data,
BUSY and raw MI.PI. Ages are from SP release, and each endpoint
has an independent CPU read.

| Parked tap | CPU aperture (Count) | Stock LAT | LAT +32 |
| --- | ---: | --- | --- |
| PI_STATUS | +203…217 | 2 busy, 2 clear | 4 busy |
| Destination last word | +203…225 | 2 old, 2 new | 4 old |
| Destination last word | +223…242 | 4 new | 4 old |
| PI_STATUS | +223…238 | 4 clear | 4 busy |
| Raw MI.PI | +223…231 | 4 set | 4 clear |
| Destination last word | +246…264 | 4 new | 4 new |

The matched CPU-END-minus-sham return differences are
−1…+1 Count at both LAT settings. The empty command can become
visible before the autonomous read retires. The observed ages
bound the independent command and PI data paths. The exact
data-ready phase, bridge queue occupancy and whether a ready
reply can pass a command that is already queued remain unresolved.

### Scalar return and SP direction

The MI_VERSION control takes 7–8 Count. Stock cartridge reads
take 108–109 Count, and LAT +32 takes 132–133. The RSP-issued END
can become visible during the scalar load. In 12 stock and 16
slow visits, the earliest possible RSP offer lies after the
CPU opening and the END marker is visible by the post-load
Cause cut. This private RSP route supplies a control for the
shared-bus comparison. The matching cart read durations differ
by zero between visits with the RSP END offer and their shams.

At the fixed SP offer the incoming DMEM marker is old at the
one-loop tap and new at the ten-loop tap. The separate
three-loop BUSY tap reports busy for all 32 incoming and idle
for all 32 outgoing arms across the two boots. The CPU backing
read in the outgoing arm sees the new word. The two primer
placements retain the same local values. Adjacent-minus-same
primer changes the dependent backing read by 0…+4 Count.
The scalar cart return changes by zero at the matched openings.
These observations distinguish the two data directions without
assigning an internal parcel clock.

### Native replay

The pinned ares passes both 584-row cartridges. Pinned Mupen
completes all visits and returns the early END flag in four
active rows of each order. Its RSP reads the old END in those
visits even though the final DPC registers show the accepted
command. It also reports busy in all 32 outgoing SP three-loop
taps. Both engines reproduce the late LAT-dependent PI data
and IRQ separation in the table.

| Scope ROM | SHA-256 |
| --- | --- |
| CBS1 `01` | `a96826e9e4aa936484108b12e060b7e2dd38384c792ea6d9324b9b594e870135` |
| CBS1 `02` | `42c5896f2669888eb28217bc7a98f4f157de6a03a57e2cf68243b40337d3e2c4` |
| Compact preflight | `f55fba6c887e09291e11abf9acc353e48b9f3627efb8ff1b8429e8b8099b129e` |

The addressed request SHA-256 is
`8553b5faff802ff7f711280fc776aedf5216292c2d46e014f48fc04527195f13`.
The evidence is in
`Accu64Validation/runs/rcp-cbus-dbus-independent-service-3925ad2777dc-scoped/`.

## PBC1 PI cartridge readback during DMA

Two independent direct SummerCart64 NTSC Expansion Pak boots pass
all 696 visits each with selectors 1 and 2. Both cross the guarded
DPC offer phases 0 and 3 with opposite visit orders. Every offer
follows the rising RI BANK bracket with refresh enabled
(`RI_REFRESH=0x007f3634` at the guard). VI is stopped and both beam
samples read zero. The compact Default row passes in 55.682 ms
from USB dispatch to completion. Independent MBC1 #2433 and PRS1
#2510 compact rows also pass on the unselected cartridge.

The DMA sources are `0x1006c900` and `0x1006c9c0`. The latter
crosses `0x1006ca00` at byte 64. Both write 136 bytes at
`0x1b6800`. The CPU requests `0x1006d84c` (`0x60a28779`).
The preceding reads at `0x1006d850` and `0x1006d854` return
`0x253fbb08` and `0xd9d17f9a`. All 340 rejected loads return
their own preceding word and leave PI_ERROR set. All 172 other
loads return the requested word. The same-PC primer swap isolates
the retained PIO value from the words being transferred by DMA.
MBC1 primes its DMA source with a direct read before offering it,
which can account for that case returning the source word.

Rejected loads take 32–35 CPU clocks from the last opening stamp
through the first dependent return stamp. Normal loads take
221–225. Against same-phase Count controls the signed excess is
+25 to +28 CPU clocks. Against parked PIO it is −189 to −186 CPU
clocks. The latest rejected and first serviced openings are
+1264 and +1271/+1272 Count within a page and +1319/+1321 and +1329
across pages. PI_STATUS after a rejected read is `0x5` during
DMA or `0xc` if DMA drained before the status sample. IO_BUSY
is clear at both observations.

Independent cursor reads still see the source at openings through
+71/+72. At +649 the crossing source sits at byte 64 while the
single-page source has advanced to byte 68. Both adjacent PIO
visits reject the load. This resolves the tested page-seam cuts.
The public cursor and CPU response leave the first driven beat
and any shorter bus gaps unobserved.

| Source | First RDRAM word | Last RDRAM word | Unprobed raw MI.PI |
| --- | ---: | ---: | ---: |
| Within one page | 1,159–1,221 | 1,256–1,287 | 1,261–1,277 |
| Across two pages | 1,224–1,266 | 1,311–1,349 | 1,319–1,336 |

These are Count envelopes across the separate visits. The archived
decoder retains the matched phase and order brackets. All 292
two-sided rejected-read IRQ comparisons overlap their Count-only
controls. Their signed PIO-minus-sham intervals span −23 to +25
Count. All transfers preserve the payload and guards.

Pinned Ares and Mupen both pass the guest grade and reproduce the
primer dependence. Each stays on the rejected path for 16 of 512
PIO visits in which the console has recovered, at programmed ages
+1264 and +1320 with identical actual openings. In those visits
the CPU-return error is −94 Count on Ares and −90 on Mupen.
Their unprobed raw MI.PI and independent destination publication
brackets overlap the hardware intervals. The changed PIO response
is measurable even when the DMA completion witnesses agree.

The [scope selectors and decoder](../memory.md#pbc1-cpu-cartridge-reads-during-pi-dma)
and the archive `Accu64Validation/runs/pi-pbus-pio-versus-dma-priority-ec611d5e3500-scoped/`
retain the exact cartridges, scout, two console packets, holdouts and
reference lock. The addressed request SHA-256 is
`1d854cb53f27c04a825f4eeae6cef5766c97be6d52c908f7c970fd24b31f45f6`.

## PBC1 single-clock PIO recovery qualification

#4034 selectors `04` and `05` pass all 740 visits on independent
ROM-direct SummerCart64 NTSC Expansion Pak cold boots. The
reciprocal runs agree on every scheduled opening and PIO tag
and error classification. Compact Default passes all eight
visits in the scoped packet and finishes in 60.679 ms from
USB dispatch to test end.

The warmed worker at `0x801a8000` retains WR_LEN at
`0x801a8234` and the visitor LW at `0x801a82b4`. The guarded
DPC Count origin and a fresh rising BANK bracket define a
phase-zero epoch at the programmed lead. The CPU triplets
verify the actual Count and half at both openings. The DMA
issues at +3 or +6 CPU clocks from that same epoch. For each
phase the visitor issues at the same requested CPU clock.
The packet retains both BANK bounds, stopped VI, the domain
readback `40/12/07/03`, and the terminal DMA payload and guards.
The compact path retains the parent worker's guarded DPC
origin and rising BANK stamps.

The sources at `0x1006c900` and `0x1006c9c0` supply 136 bytes
to `0x1b6800`. The cross-page arm reaches the 512-byte seam
at byte 64. The mid-transfer PIO at +1283 rejects both
primers in both offer phases. Its matched cursor peer sees
66 bytes in the aligned arm and 64 in the crossing arm.
The independent idle and post-drain arms service both PIO
requests. The 156 phase-matched pairs include all parked
and active primer visits that share the same opening. Parked
return apertures agree exactly when the offer phase moves.

| Source | Offer phase | Last rejected / first serviced PIO | Final cart cursor | Last RDRAM word | DMA_BUSY clear | Raw MI.PI set |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Within one page | 0 | 2531 / 2532 | 2511…2543 | 2523…2573 | 2523…2557 | 2535…2554 |
| Within one page | 3 | 2534 / 2535 | 2511…2543 | 2526…2576 | 2526…2560 | 2538…2557 |
| Across two pages | 0 | 2649 / 2650 | 2629…2662 | 2641…2692 | 2641…2675 | 2653…2672 |
| Across two pages | 3 | 2652 / 2653 | 2629…2662 | 2644…2695 | 2644…2678 | 2656…2675 |

The PIO columns are exact CPU issue clocks relative to epoch.
The observer columns span the last old sample's issue through
the first new sample's dependent close in separate visits.
MI_VERSION peers share each observer opening. The tested 3-clock
offer change shifts the PIO cut by exactly 3 clocks in each
geometry while the parked aperture stays fixed. At +2532 and
+2650, phase 0 returns the requested word `0x60a28779` with
terminal PI_STATUS `0x8`. Phase 3 at the same opening returns
the preceding word, `0x253fbb08` or `0xd9d17f9a`, with
PI_STATUS `0xc`. Both primers keep that classification over
three consecutive openings in each geometry. Each reciprocal
run grades eight rejected and eight serviced near-window
flank visits nine clocks from the measured cut, in addition to
the page-seam and idle controls. The exactly adjoining cuts
retain their observed reply and timing.

At the first serviced opening, the independent visitors see
the terminal cart cursor, the new last RDRAM word, and clear
DMA_BUSY and IO_BUSY with the PI-local IRQ bit set. The raw
MI.PI visitor still reads clear at that same opening. The
cart, publication and BUSY brackets overlap the PIO cut.
The measured CPU replies distinguish recovery from the raw
MI.PI state at the same opening. The relative order of the
internal transfer and idle edges remains unresolved. The
post-visitor raw MI comparison with the matching MI_VERSION
control has two-sided shifts of −43 to +45 CPU clocks.
One-sided observations retain their open lower endpoints.
Unprobed MI.PI spans +2522…+2555 and +2524…+2557 clocks
for the two aligned offer phases. The crossing arms span
+2638…+2671 and +2642…+2675.

The pinned Ares and Mupen64Plus stacks from the parent
qualification both complete 740 visits per ROM and fail the
eight graded recovered flanks in each order. Ares recovers
18 opening clocks later than the console in both geometries.
Mupen64Plus still rejects through the last dense opening in
each geometry and services the separate post-drain control.
Ares rejects 144 console-serviced PIO visits per order and
Mupen64Plus rejects 172. The native timings, exact ROMs,
component identities and original-console packets are in
`Accu64Validation/runs/pbc1-pio-recovery-dense-phase-scoped/`.

## PBC1 dependent PI return qualification

[#4034 selectors `06` and `07`](../memory.md#pbc1-dependent-return-timing)
each pass 276 visits on original NTSC Expansion Pak direct SC64 boots.
The 200 independent observations paired with MI_VERSION in each packet
match the actual opening, offer phase and RI BANK interval. The grade
checks exact CPU-clock apertures for 144 PIO replies and 76 register
peers per order. The compact Default row retains eight original visits
and adds 240 visits, including 120 PIO and 64 register timing checks.
The compact row passes in 118.321 and 120.278 ms after the dense and
reverse return scopes in a warm session.

The two early openings reject in 32 CPU clocks with either primer, in
either geometry. The parked and post-drain reads pass in 221 or 222
clocks at their respective Count phases. At the end of DMA, successive
rejected openings take 37, 36, 35, 34, 33 and 32 clocks and share one
dependent closing stamp. The last-word publication and the return
sequence move by three clocks between the dense and short schedules on
the same ROM. Separate last-word visits at the reference recovery age
minus 9, 6 and 3 distinguish the publication phase. Both outer markers
must bracket the change. The middle marker selects the exact rejected
latency in the final packet.

| Geometry | Offer phase | First/last openings of 37→32 sequence | Shared dependent close | First serviced issue |
| --- | ---: | ---: | ---: | ---: |
| Within page | 0 | 2529 / 2534 | 2563 | 2535 |
| Within page | 3 | 2532 / 2537 | 2566 | 2538 |
| Cross page | 0 | 2647 / 2652 | 2681 | 2653 |
| Cross page | 3 | 2650 / 2655 | 2684 | 2656 |

Issue times are relative to the guarded DPC epoch. The aperture starts
three clocks before the LW. The fixed closing stamp shows that the last
rejected replies wait for an edge coupled to DMA progress. The register,
publication and interrupt brackets leave the internal grant and receiver
ordering unresolved. The near-edge tag and PI_ERROR are retained
together. The clock verdict uses the observed response class, and
the separated controls independently require the expected class.

On the exact forward ROM, a888 and a891 take 33 CPU clocks on all
16 early rejected visits, m887 takes 41, and m891 takes 17. All four
also miss the later recovered flank. The packet preserves the timed
misses alongside the independent phase and recovery failures. Their
original tested-1 packets reproduce byte for byte.

Scorer replay rejects all 16 shortened and all 16 overcharged early
replies per order, and 36 final-packet replies forced to a fixed
duration. It also rejects a common offset to the PIO and register
returns, incorrect rejection and primer responses, and a missing
last-word bracket. The same checks cover the compact row. A replay of
196 unaltered dense-path observations verifies the earlier publication
phase with the production scorer.

[Scoped ROMs, console packets, native comparisons and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/pbc1-dependent-reject-latency-d7141c674b25-scoped/README.md>)

During PCD1 integration the Default row reported 37 clocks at an opening
that had taken 32 on the prior main ROM. The opening stamp, MI_VERSION
control, retained reply and last-word value matched. An isolated
parameter-zero capture reproduced the same 12 timing flags without
dispatching PCD1. A matched control with the priming load omitted
reproduced all 12 flags. Reading the destination row advanced
publication beyond the old bracket. Reading the adjacent 2 KiB row in
the same bank established a closed destination row and passed the
original bracket and return grade at the same offer and read PCs. The
dense recovery and dependent return paths share this preparation.

## RTC1 reciprocal three-client and sustained holdout

Two independent direct SummerCart64 NTSC Expansion Pak cold boots
passed all 1,128 RTC1 (#4036) visits with reciprocal schedule order.
Selector 3 passed all eight compact visits. The unselected ROM's
Default #4036 dispatch returned MATCH in 104.6 ms from USB RUN.

| #4036 scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `4fe62ad28cc9cd817e73b9a60e340894596ea991ae8cd38cd45fa0a32f730165` | `fc48c1c72a423799eb75072289ea609215904aa2972f4a5c4aadbfeb1430c6cc` |
| Reverse | `48ca453a2d73e6ac22ef63c8d48627fcaf9ce572c2387c994868d997383b7729` | `560b895ec0c8faecd4ffabdc753108244f32c17029dcd6c405bc1e71ae5ce2ba` |
| Compact | `3b2528eac1c34b05dae4d71170c4acdb78f5338f9f334ee040e1e54805dfee09` | `7b8174e933084fc6b6de7239e389170724ae9085f0abc63b3ba68fe2709f0566` |

The installed image starts at `0x80216000`. The Count opening,
incumbent END, RSP release, follower END, train extension, CPU demand
and post-retirement probe are at `0x80216160`, `0x802161a0`,
`0x802161b0`, `0x802161e8`, `0x80216208`, `0x8021627c` and
`0x80216360`. The RSP offer and primary tap are at IMEM offsets
`0x1b4` and `0x650`. VI was stopped at half-line 192 with
`H_START=0` and `V_START=0x03ff0000`. Both RI BANK states were
represented with stock refresh `0x007e3634` after masking BANK.
Relative to the opening, the last VI anchor was −1405 to −900 Count,
incumbent END was +3 to +5 and RSP release was +5 to +7. The follower
END was +202 to +204 or +222 to +224 Count, and the CPU-demand
brackets across both schedules covered +213 to +266 Count.

Both boots confirmed DPC-first readiness at gate 198 and SP-first at
218 in all 120 pair and triad latch visits per gate and owner state.
Behind the mapped owner, the cursor, latched follower END, SP busy
and still-old word witnessed both followers pending in 18 visits per
boot. Paired reads saw the new SP word before the terminal DPC
cursor in both readiness orders behind the mapped owner. In the
parked early schedule the cursor reached END before the SP word
appeared. The parked late schedule showed the reciprocal public
order. In the early mapped triad the CPU load consumed 27 Count
on the separate page and 23 on the incumbent page. It consumed
22 Count in both late placements. These four timings repeated at
both page swaps and in both boots. The corresponding parked triads
took 32 and 33 Count at the early and late gates.

All mapped pair and triad row-probe vectors favored the DPC page
with `[22,18,22]` or `[21,18,21]` Count. Eight forward and nine
reverse cases also passed the bank, beam and solo-calibration match.
The other vectors remain individually recorded. The public ordering
depends on the incumbent and readiness phase. The CPU reply, SP-word
and DPC-END intervals overlap across the triad, leaving the first and
subsequent internal grants unresolved. The CPU row effect establishes
a latency difference rather than a grant order.

The replenished arm posted its two END extensions at +52 to +54
and +115 to +118 Count. Its finite-prefix counterpart held END at
`0x1d1400`. In the best-populated matched aperture for each page swap
and boot, the span from the earliest possible SP offer to the first
proven new word was at most 70 Count (early prefix), 72 (early train),
108 (late prefix), or 110 (late train). Every matched late aperture
bounded the train at 115 Count or less. The report retains the wider
or incomplete early apertures. In every late train boot and page
swap, paired reads witnessed one or two distinct public cursor
advances while SP was busy and its tag was absent. The sampled
positions were `0x1d1598`, `0x1d15b0` and `0x1d15d0` in the same
128-byte milestone. No full parcel crossing was isolated inside a
waiting bracket. The two-parcel waiting-age threshold and a global
deferral bound remain unresolved.

The INC2 #1507/0x9c, RHG1 #1507/0x50, SPW2 #1596/4 and RPY1 #4024/1
holdouts passed on the same candidate. Both exact-ROM ares replays
measured 26 Count in the parked CPU-only control, above the original
16–23 Count interval. Both Mupen64Plus replays missed the early
DPC-first latch check and returned no mapped both-pending witness.
The host suite ran 478 tests with 42 optional skips.

The sealed predictions, subsequent calibration record, exact ROMs,
raw packets, phase-conditioned apertures and emulator identities
are in `Accu64Validation/runs/rdram-three-client-and-sustained-holdout-fe13a321f2c9-scoped/`.
[Fixture and scope selectors](../contention.md#three-client-readiness-and-mapped-train-deferral).

## RTC1 finite SP deferral with mapped parcel tags

Two reciprocal original NTSC Expansion Pak boots passed all
1,124 visits of [#4036 parameters 4 and 5](../contention.md#full-parcel-markers-in-the-rtc1-train).
The eight original readiness controls also passed in each boot.
Both page swaps, both replenished lengths and all three SP
offer schedules qualified the two solo fill tags, a cursor past
the second tag and the final FullSync audit.

| SP offer schedule | Lower endpoints of old and busy samples (Count) | Earliest upper endpoint for a new SP word (Count) | DPC advance upper bound in a single visit |
| --- | ---: | ---: | ---: |
| Early | 146–152 | 208 | 104 bytes |
| Late | 263–269 | 368 | 104 bytes |
| Shifted late | 281–284 | 388 | 80 bytes |

The time bounds are relative to the CPU opening. The byte bound
uses an RSP cursor read before the SP offer and a later cursor
read after the new SP word. The tightest such bounds repeated
with one or two END extensions and both source placements.
With the shifted late offer, the recorded cursor moved from
48 bytes before the aligned marker to 32 bytes after it.
Separate visits still saw the old word at the latter cursor.
This witnesses one aligned milestone within a shorter-than-parcel
interval. The crossing time relative to the SP offer remains
unresolved. The independent color samples qualified the stream
endpoints and left a full parcel while SP waited unproved.

The 194 forward and 179 reverse phase-matched extension
comparisons agreed on the sampled SP word. The archive retains
15 forward and 12 reverse old-word cuts without a matching new
endpoint. The independent CPU demand took 28 Count on the
incumbent row and 31 on the third row in the early replenished
arms. At the one strictly matched color-load contrast the
observed cursor was 16 bytes behind the dry visit and the
marker bracket and SP word agreed. Other probe contrasts retain
their raw results and unmatched status.

Both exact ares replays passed the final color audit and missed
16 timely solo color grades. Both Mupen64Plus replays passed the
parcel rows and missed four of the original RTC1 readiness
controls. Raw packets, exact ROMs, emulator identities and
scope receipts are archived in
`Accu64Validation/runs/rtc1-full-parcel-deferral-holdout-scoped/`.
The request SHA-256 is
`e7fd7b84799be81a3f015e6b01c679debf0661865f84df65d10a140be38020c8`.

## PCD1 PI DMA across a Count write

Both [#4073 reciprocal scopes](../memory.md#pi-dma-across-a-count-write)
passed 112 visits on independent NTSC Expansion Pak SummerCart64 direct
boots. The 72-visit compact scope and ordinary Default passed. Ordinary
dispatch took 95.294 ms. A separate boot's cold and warm dispatches
passed in 108.829 and 100.692 ms. PBC1 #4034/1 and SDC1 #4072/1 passed
their 696- and 96-visit holdouts.

The active write is bracketed at 407–429 DPC ticks after the launch-clock
sample. The write lanes differ in Count by −95, +98 and +99 across
the local Count reads. All three see the same second-buffer cursor,
last word, BUSY and raw MI.PI at each matched aperture. The cursor
progresses from +128 to +130 across the reuse cuts. The last word
is old, BUSY is asserted and MI.PI is clear at the early independent
retirement cuts. The late cuts see the new word, BUSY clear and
MI.PI asserted. A completed write preserves the asserted interrupt.

In the narrow first-buffer cut, the write interlock moves the DPC
opening from 466 to 467 ticks. The cursor changes from +34 to +36
bytes across that interval. A separate later NOP at 468 ticks also
sees +36. The same-ROM archived ares and both Mupen64Plus builds
match every write tap and report +36 at both earlier NOP cuts.
Their boot identities omit the SummerCart64 calibration. Their
verdicts apply the functional and matched-write checks. The
two-byte difference is present without a Count write. These
samples bound the guest-visible transitions and leave the exact
internal fractional deadlines and additional launch phases open.

[Scoped captures and scorer replay](</Volumes/TAS-Mini External/Accu64Validation/runs/pi-dma-across-count-change-bb99a5f7dcfc-scoped/README.md>)

## CRB1 external register service during a waiting SP request

Both [#4124 paths](../contention.md#external-register-reads-during-a-waiting-sp-request)
passed on the original NTSC Expansion Pak console. The independent direct
SummerCart64 boots returned 1,032 visits per expanded traversal. Default's
390 visits passed, and the unselected ROM's ordinary dispatch took
119.761 ms. All 1,444 #4036/06 holdout visits matched their archived
checked witnesses. The fixture restores SP, DPC, VI and the MI mask
through the shared probe cleanup.

At the matched launch the first sampled SP word and BUSY clear move
from RSP slot 12 to 21 when the DPC range grows from 1,120 to 1,536
bytes. The first positive VI read-response cluster starts 12 CPU clocks
later. Its four-clock peak moves from opening 2752 to 2764. The
same long range also shows later shifts of −2, +4 and −4 CPU clocks
and returns to zero after the DPC list drains. All 432 signed contrasts
agree across the two boots. The MI read and posted VI write keep
their matched return intervals. The posted echo verifies the value
after settlement. The exact acceptance and return-grant times remain
observational.

Default and both expanded paths reject the early-only, whole-gap
blocking and no-late-change timing mutations through the ROM timing
result. The old/new DMEM word and BUSY controls independently reject
an unchanged SP publication time or premature retirement.
The request revision is
`38693d7f6cb19c8832084862a05ec7f4a42e881f0a19c941047ba25ec9490ced`.
Exact ROMs, raw captures and scorer replay are in
`Accu64Validation/runs/cbus-ri-ready-bypass-5a57dac68bb6-scoped/`.

### SBR1 stalled SP memory loads

The #4125 ROM with displayed code revision `95a8e5654` has SHA-256
`8e8d22c56a545c6836f2467f3ce9bf1315af1f17cfd7d86f90ff115842c312dc`.
The exact cartridge, request snapshot, EEPROM seed and scoped packets
are in `Accu64Validation/runs/sp-blocked-release-8e8d22c56a54-scoped/`.

The fixed CPU LW at `0x801a6538` issues 111 CPU clocks after the
pre-release Count tap. The cold NTSC Expansion Pak visit grid covered
all six guarded DPC phases. DMEM and IMEM each measured 33 / 34 / 33
CPU clocks in the quiet fixture, 68 / 67 / 67 with 136 bytes, and
89 / 88 / 88 with 256 bytes, repeated in the second set of three
phases. SP_STATUS and MI_VERSION kept their quiet return times.
Moving CPU issue through the wait moved the elapsed measurement
inversely and left the dependent close on the same phase-specific
plateau. The extra 120 bytes moved that plateau by 21 CPU clocks.

The 306-visit compact case took 142.883 ms from the menu. In one
separate boot it took 142.856 ms before the holdouts, 132.932 ms after
#4122 and 117.429 ms after #2689. All three dispatches were under the
200 ms budget. Both holdouts passed within the reordered boot.

A CPU IMEM read took one slot from resident RSP instruction progress
at the same fixed CPU issue where a DMEM read waited without paying
that extra RSP clock. The single frozen END and SP signal offers saw
one extra RSP clock at slots 96 and 110 with the CPU read present,
respectively for the short and long transfers. The other sampled
slots had zero paired displacement during active DMA. Quiet controls
registered a one-clock displacement at two alternating earlier slots
per phase. The separate BUSY taps identify the falling edge in the
RSP slot grid without a CPU register read during the LW. The first idle
slots were 92 and 106 respectively, four slots before the single-offer
displacements. An isolated RSP BUSY read at slots 96 and 110 also
added one RSP clock with the blocked CPU load. The early BUSY read at
slot 54 precedes the length instruction and shifts the dependent
CPU close by one or two clocks, depending on phase. That read is outside the
unprobed load-return timing contract.

With a local readback at either neighbor of the offer, both endpoints
still exposed their expected old and new states. RSP progress was
displaced by two clocks for the preceding tap and one clock for the
following tap at each release cut. Both matched slot-80 controls
had zero paired displacement. A read-only END tap at each release
cut added one clock even with the END latch parked. The affected cut
stayed fixed as CPU issue moved among +102, +111 and +126, and moved
14 RSP slots later with the longer descriptor. These observations
place the small interaction near release and leave exact bus grants
and path topology unresolved.

The idle CPU and RSP status writes calibrated a separate shared-target
collision. Both initial signal states were retained at CPU offer ages
104–105 in phases 0 and 3, 103–104 in phases 1 and 4, and 104 in phases
2 and 5. At earlier and later ages the expected last writer won.
Terminal RSP progress remained unchanged during those collisions.

Native replay of the ROM scorer rejected quiet timing substituted into
24 fixed-issue active memory loads in Default. It rejected a DMEM-like
stall substituted into all 24 active register controls. Both the
missing IMEM instruction-slot displacement and an invented DMEM
displacement failed all 18 applicable controls per target. Removing
the release pulse failed 24 DPC control visits. Adding the same pulse
to every interior wait failed 24 visits at slot 80. Exact visibility,
source and destination words, untouched suffixes, and the independent
DMA_BUSY samples also have replay challenges in the receipt.

[Fixture](../contention.md#sp-memory-loads-across-dma-release)

### RTJ1 joint SP and DPC phase translation

The #4128 cartridge with displayed revision `8faaaa0b8` has SHA-256
`7357567d0bbfbd96633ad76f0f715f83d72fac5d34cfb734a10038e5be339402`.
The receipt, original-console packets and executable are in
`Accu64Validation/runs/rcp-joint-phase-translation-7357567d0bbf-scoped/`.
The bench used direct SummerCart64 boot on the original NTSC console
with Expansion Pak, a neutral controller receiver and the archived
RTX1 EEPROM seed.

The compact selection has 312 visits and took 146.123 ms from the
console menu. The same boot order used to investigate a warm failure
then passed with 145.985 ms before the legacy scopes, 120.138 ms
after #4036, and 131.078 ms after #4024. All three warm-sequence packets
completed every visit. The two related tests passed in the same boot.

The initial warm failure had the same first-visit launch ages, cursor
and 18-Count page probe as the passing cold control. Its first result
flags instead contained stale scratch data before validation began.
The shared crossover planner now clears the entire visit record.
Native replay exercises the production planner with occupied scratch.
The repaired cartridge passed the original failing test order.

| DPC age from the translated opening (Count) | Last-page signature |
| --- | --- |
| 1363.0 | SP |
| 1363.5 | SP |
| 1364.0 | SP |
| 1364.5 | DPC |
| 1365.0 | DPC |

Both targets and both page assignments gave the corresponding
calibrated signatures over the 16 joint shift steps, including the
two-CPU-clock offset and the alternate BANK-relative reference. The
phase-relative DPC boundary was between +1364.0 and +1364.5 Count in
RTJ1's warmed fixture. The archived RTX1 reference switched between
+1363.5 and +1364.0. The difference between fixtures remains a setup
effect, with the RTJ1 sweep holding its own primer and relative launch
ages fixed.

Solo and separated-order controls gave an 18-Count hot probe. The
cold probe gave 22 Count, with a 21-Count result on the odd steps in
the two-CPU-clock offset trajectory. The ROM accounts for that
phase-specific observation cost. The local RSP taps preserve their
outcomes along each trajectory. Inactive SP controls inherit the
previous public DMA cursor, so this field can differ with visit
order while the page signatures and timing witnesses agree.

An individual trajectory steps by two RCP clocks and therefore
samples one parity of the projected CPU offer coordinate at each
cut. The additional CPU offset visits the other projected parity at
+1363.5 and +1364.5 Count. Both trajectories project to the same
parity at +1364.0. The receipt lists the observed residues separately
from the nominal 16-step schedule. These bounds leave the internal
arbitration epoch and unvisited residues unresolved.

The production scorer replay rejects single-clock changes to SP,
DPC or the CPU observer, a late probe moved on its own, a primer
moved away from the pair, and a missing or extra joint step. It
rejects two hot or two cold pages for the active pair and the wrong
last page for both the separated and the calibrated boundary cases.

[Fixture](../contention.md#joint-phase-translation-of-the-sp-and-dpc-pair)

#### Single-probe clock grading

The SBR1 grading ROM SHA-256 is
`2098e62a617d31142a94081ab2fadfbc6327d9e893fae3367d46c6b05c9d3881`.
The cold /0, /1, /2, /5, /6 and /0xf packets, decoder, and native
scorer replay are in
`Accu64Validation/runs/sbr-clock-progress-grading-2098e62a617d-scoped/`.
Each dense END or SIG2 command sweep now grades 1,656 exact
intervals from guarded DPC origin phases 0–2. In each sweep, 12 of
828 matched DMEM/sham pairs have a one-clock displacement. Both
immediate neighbors of each DMA release slot have zero paired
displacement at every phase. The alternating DMA sham delay is
also independently graded.

Default grades 66 single-probe visits in its 372-visit set. The stock
ROM's cold dispatch took 163.550 ms. The production replay rejects
a shared one-clock elapsed shift in all 66 new visits, a one-slot
shift of the clock pattern in 30, and a missing paired displacement in
nine. The archived a1051 and corrected m1052 native packets fall
within the 208–209-clock range but fail 186 exact checks per dense
scope. The earlier m1051 packets fail all 1,656 progress checks
per scope. These failures reach the final exact result row.

### SRS1 consecutive issue clocks

The [#4133 companion](../contention.md#consecutive-cpu-issue-clocks-during-a-blocked-sp-load)
qualified on original NTSC hardware with Expansion Pak in direct
SummerCart64 boots. Compact Default passed 276 visits at 130.906 ms
from menu dispatch. The reciprocal captures cover 1,776 unprobed
visits and 1,590 medium, 1,638 long, and 1,044 short-and-quiet
probe visits per order. The original #4125/01 holdout covers
1,818 visits.

The first waiting issue is +96 in phase 0 and +95 in phases 1–2,
with the same cuts in phases 3–5. A narrow onset transient raises
the absolute dependent close by up to three clocks. Between +107
and +116, every issue in a fixed launch phase has the same absolute
dependent close. For 136, 256 and 448 bytes the closes in phases
0–2 are 176/175/175, 197/196/196 and 242/241/241 CPU clocks.
The CPU triplet measures the dependent close from the pre-release
Count witness. The final issue ring straddles the first quiet-floor
latencies at 146/145/145, 167/166/166 and 212/211/211 respectively.

The quiet one-tick RSP delay moves with CPU issue. In each active
DMA width the 19-slot clock pattern starts at slot 73 in the sham
and load arms. Relative to the identical sham, the load adds one
tick only at slot 96, 110 or 140 for these three widths. The 512-byte
scout gives a release slot of 148 and a later plateau. The 448-byte
graded case reaches the quiet floor within the original CPU runway.
Interior null observations bound the visible displacement for the
frozen END operation. Private retry and acceptance remain unresolved.

The ROM rejects a coherent issue-phase sawtooth on 126 unprobed
visits per order and 36 Default pairs. Removing the paired release
tick fails all 33 expanded probe pairs per order and 27 Default
pairs. Removing the shared cadence from both arms fails 657 expanded
probe pairs per order and nine Default pairs. Original a1051 and
m1052 traces miss all six matched release cuts on each of the
historical #4125/01 and /05 selections. The exact new Default ROM
also fails on both pinned reference emulators with CPU timing and
RSP progress flags.

## CGR1 CBUS reply and command visibility

The [#4132 fixture](../contention.md#matched-cpu-commands-across-delayed-sp-service)
ran on the original NTSC Expansion Pak console, using direct
SummerCart64 boot, a neutral receiver and an isolated EEPROM seed.
The qualified ROM displays revision `d333b6542` and has SHA-256
`bce6c18bcc6da4d3e23248e726bfc1d2c24576a15d1933e9c241deddc65a3ddd`.
Its compact dispatch took 97.577 ms. Exact ROMs, packets, guarded
launch witnesses and production scorer replays are in
`Accu64Validation/runs/cbus-ready-gap-retry-bce6c18bcc6d-scoped/`.

At the fixed RSP issue step 3, the parked arm changes from old
word with BUSY to new word with BUSY clear at local slot 12.
The 1,536- and 4,096-byte DPC ranges reach that transition at
slot 22, and delaying DPC END 12 Count restores slot 12. The
independent DPC launch sweep extends the wait to slot 23 for
the +2 Count opening. Old word and BUSY are visible at every
preceding tested local slot through 22.

The first positive VI read-response displacement spans CPU
clocks 2748–2754 with the parked or later DPC opening, and
2761–2769 with the original long opening at the same SP issue.
At the original long opening, steps 1–7 have the same
2761–2769 cluster. Step 0 instead has its first cluster at
2769–2777. Later responses have both signs. The live and sham
cursor histories differ even when their sampled cursors agree
at the word-publication boundary. A VI read at clock 2742 also
changes the active local word, BUSY and cursor at some taps.
These are bounds on observed command and response effects.
The private retry cadence remains unresolved.

A CPU SP_STATUS SET_SIG2 store at +1380 Count retires in the same
CPU window with and without the mapped wait. On the second half
of that Count the active long arm still shows clear SIG2 at RSP
slot 8 and shows it set at slot 12. The parked and later-DPC arms
already show it set at slot 8. The local SIG2 tap supplies an
independent visibility witness.

In the original warm CRB1–RTX1 order, the first RTX1 visit
matched the cold offer brackets and 18-Count row probe. Its
flag word instead matched the bytes at that offset in CRB1's
preceding scratch packet. Clearing each planned RTX1 row
repairs the same sequence. The qualified CGR1 compact runs
took 98.126 and 72.020 ms before and after those holdouts.

### CGR1 phase-matched VI displacement

The follow-up ROM displays `b1ca84a01` and has SHA-256
`e0967c90528f41c03835490d0dcba6af8cbace956fed76add5bcebc736fc3ad0`.
Exact ROMs, raw packets and grader replays are in
`Accu64Validation/runs/cgr1-vi-displacement-e0967c90528f-scoped/`.
Compact Default passed in 145.420 ms. Both stock history orders
passed on independent original-console boots and in a reordered
warm run with the legacy holdouts.

Both SP masks use the same guarded DPC Count origin, enabled
refresh aperture, +1090 Count DPC offer and +1160 Count SP release.
At CPU clock 2742, the dependent VI read leaves the new SP word
and clear BUSY in all three local slots 15–17. NOP and MI_VERSION
leave the old word and BUSY set in the same active arms. Independent
cursor taps see `0x1d14e0` for active VI and `0x1d1530` for
active NOP and MI. The sham VI cursor at slot 15 is `0x1d1528`;
its slot 16 and 17 readings agree with NOP and MI at `0x1d1530`.
Both CPU-clock flanks retain the old word and set BUSY when SP
is active. These are guest-visible effects of the qualified
command and launch phase.

The ROM grades 54 independent taps in Default and 162 in each
stock history order. Transplanting only the NOP cursor into the
active VI arm fails the cursor grade. Transplanting its old word
and set BUSY together fails the two SP witnesses with the captured
CPU close intact. The two archived emulator transplants also fail
the new local grade. Other cuts in the history sweep remain
diagnostic.

## DRT1 DPC return tails

The [#4134 fixture](../contention.md#dpc-return-tails-and-sp-publication)
ran on the original NTSC Expansion Pak console with direct
SummerCart64 boot. All 364 Default visits passed, and menu dispatch
took 161.907 ms. The four tail and phase scope pairs cover 1,216,
1,284, 1,280 and 1,280 visits per order. The independent release
shift adds 1,224 visits per order. CGR1 /09 and /0b retain their 872
original witnesses each.

At END +1090 and SP step 3, zero tail words give new DMEM data
and idle BUSY at slot 12. One through nine give slot 21, and ten,
eleven or the full train give slot 22. CUR at slot 12 still
distinguishes the truncated ranges. In the full train sham, the
cursor reaches qword 141 at slot 4 and qword 151 at slot 30. The
active SP arm sees 141 at slot 3 and stays at 150 through slot 32.
At step 0, all tail lengths reach the SP publication edge at slot
12. When END permits, the first following DPC word is visible at
slot 28, as it is in the independent late-END active control.

At END CPU clock 2188, the +1092 first-half cut, the slot-4
CURRENT sample remains qword 140 in the step-1 SP sham while the
lower Cause bracket moves from 1390 to 1394 Count. The step-0 sham
moves at clock 2189. At clock 2189, starting SP three Count later
at step 0 gives first new data and idle BUSY at slot 24, with CUR
148 at slot 12. With the unshifted start at step 4, the corresponding
observations are slot 22 and CUR 150. The nominal combined offsets
match, and the original +1090 control matches across those starts.

Production scorer replay rejects the fixed-width tail substitution
at all eight applicable expanded visits per order. A one-slot-per-word
substitution fails all 38 expanded visits where it predicts a
different observed SP side. Erasing the sham marker shift fails seven
low-step phase observations in each order. The isolated observations
bound the public return sequence and leave private grants unresolved.

### DRT1 tail length by SP offer phase

The follow-up ROM SHA-256 is
`bdea39c7026ecb62aed4509e5f54dedb53ee1e6902d7f1bc47829767aa3de99b`.
Its raw packets, decoder and scorer replay are archived in
`Accu64Validation/runs/dp-tail-phase-cross-bdea39c7026e-scoped/`.
The 630-visit /0xb and /0xc cold runs agree at every matched tap,
with intersecting RI BANK brackets. The guarded DPC origin and
the original unshifted release hold CPU END at clock 2185.

At SP step 1, END 141 and 145 bracket the first new DMEM word
and first clear BUSY between slots 22 and 23. END 150 and the full
512-qword train bracket both between 23 and 24. The full train at
step 7 puts both between 17 and 18. The retained step-3 and step-0
controls give first new and first clear at 22 and 12 respectively.
The offer-relative floor of 21 misses the two short step-1 arms and
the step-7 arm. The DP-relative floor predicts each of these edges.
At step 7 the first CURRENT tap sees qword 143 in the active arm
and 142 in the sham. The first qword 141 slot is projected from
the matched progression.

Default retains the previous 364 visits and adds 32 matched
witnesses. The production final report rejects the offer-relative
model in 14 visits per dense order and four compact visits. A
one-slot error in word publication or BUSY clear fails 14 visits
per dense order and four compact visits in either direction.
The exact CURRENT and sampled Cause brackets separately check
the opening and sham witnesses.

## DLK1 CPU reads during a clipped DPC return

The [#4135 fixture](../contention.md#cpu-reads-during-a-clipped-dpc-return)
ran on the original NTSC Expansion Pak console with direct
SummerCart64 boot. The 258-visit Default passed in 134.028 ms.
Reciprocal scopes cover the full and parked sweep, clipped END
widths, independently tapped CURRENT, a delayed SP launch and
the sampled response edges. The original DRT1 /01 and CGR1 /0f
holdouts cover 1,216 and 960 visits respectively.

With SP DMA annulled, DMEM reads at CPU issue clocks 2737–2739
and 2748–2751 close later for each of END 141, 149 and 150. END
140 has no extra DMEM or VI close time over the same sweep. In
the latter positive cluster, the DMEM delay is 4/2/2/2 clocks
in issue order and measured CURRENT matches the NOP controls.
Earlier DMEM probes can advance or delay CURRENT even when the
CPU read duration itself stays at the parked floor. These changed
histories are measured and graded separately from the response
estimate. The long train also retains later delay windows and
repeats the sequence 78 CPU clocks later across the sampled grid.

Shifting the sham SP release by 48 Count shifts the independent
Cause bracket from `[1382,1389]` to `[1430,1437]`. All 936
matched dry CPU close brackets agree with the original launch.
MI_VERSION keeps its phase-specific reference in both. A response
window survives with no SP DMA, and its width does not grow
across the tested nonempty clipped tails. The scope resolves public
CPU and CURRENT observations. Private occupancy and recovery
intervals remain unobserved.

Scorer replay rejects removing the DMEM delay in 14 compact and
28 full-train visits per order and extending the delay with a
longer clipped tail in all eight expanded mutations per order.
The exact candidate Default ROM completed on the two pinned
reference emulators and failed CPU timing, phase and CURRENT
checks. The archived a1053 and m1053 comparison covers the
earlier CGR1 and DRT1 fixtures separately.

## DLP1 local SP offers across DP return

The [#4136 fixture](../contention.md#first-and-continuing-dp-parcels-with-local-sp-offers)
uses the guarded DPC phase and a same-page prime after a rising RI
BANK bracket. The cold /9 and /a packets match all 1,816 visits.
The cold /b and /c packets match all 1,582 visits. Separate data,
BUSY and CURRENT taps retain the original RSP offer PCs and dry
Cause boundaries. The ROM SHA-256 is
`df6ba4ac4a686dff3146bc66a3f9a7542c3725ba18a5764aff7dc333db350034`.
The exact ROM, packets and production scorer replay are archived in
`Accu64Validation/runs/dp-local-address-overlap-df6ba4ac4a68-scoped/`.

Both mapped lengths first match the SP-only 17-slot interval at
offer 13. Offers 11 and 12 both reach first new DMEM and clear BUSY
at slot 30. CURRENT for qword 11 follows the sham through offer 14.
Offer 15 delays it from 42 to 43 while preserving the SP interval.
The active qword 11 edge continues to move one slot per offer
through offer 25. The first parcel also has a transient one-qword
lead at the offer +2 CURRENT tap for active offers 13 through 22.
These schedules bound observed progress and leave private grant
and command occupancy intervals unresolved.

Default retains 296 original visits and adds 176 matched taps.
It took 125.811 ms before and 104.001 ms after the warm #2689
and #4136/5 holdouts. Both holdouts matched the archived packets.
The final guest scorer rejects a universal solo SP interval in
12 visits per low-sweep order and four in Default. It rejects
an extra SP slot for the successor in 26 visits across the two
sweep halves per order and ten in Default. Keeping qword 11 at
its sham timing fails 66 visits across both sweep halves per
order and three in Default. The archived issue-24 native delay
fails three high-sweep visits and three in Default.

## DLK1 long-train launch origin

The [long-train fixture](../contention.md#cpu-reads-during-a-clipped-dpc-return)
passed 74 visits per reciprocal order and 278 compact Default
visits on independent direct-SummerCart64 boots. The stopped-VI
DPC opening and its RI BANK bracket supply the phase reference
for both the expanded and compact checks. The ROM displays
`c23e97d` and has SHA-256
`b9a3e2b9044974e7b41bbbb7de10634a613b4fb7c5cd01af519fd8f447ec9f16`.
The ROM, raw scopes, decoder and scorer replay are in
`Accu64Validation/runs/dp-long-train-sp-origin-b9a3e2b90449-scoped/`.
On a separate boot, the warm /00, /07, /09, /00 sequence matched
all 2,752 retained and new observations and their RI brackets.
The two compact dispatches took 106.533 and 79.646 ms.

At the fixed CPU END opening, the first local samples showing
qwords 131, 141 and 151 occur at slots 263, 289 and 315 from SP
release. The 48-Count delayed release moves them to 199, 225
and 251. With END written by the running RSP, qwords 1, 11,
71, 131, 141 and 151 first appear at slots 21, 47, 203, 359,
385 and 411 from local END at both release times. In each arm,
BREAK at slot 96 has the same Cause bracket with a parked and
mapped range. It spans 81–88 Count from release in the CPU-END
arms and 85–92 in the RSP-END arms. The bracket moves 24 Count
when BREAK moves 32 local slots.

On the wider scout, the pinned ares and Mupen experimental
builds lead the three late CPU-END edges by seven slots in the
original launch and one after the delayed launch. Both match
all six RSP-END edges. They reject the final forward scope on
the cursor and phase checks. Both rebuilt stacks reproduce their
respective archived /09 payloads byte for byte.

Production scorer replay catches a one-qword shift at 54 live
CURRENT visits per expanded order and 12 compact visits. Moving
the dry BREAK bracket four Count fails 16 expanded and eight
compact visits. A lead that accumulates after the first edge
fails 16 expanded and four compact visits. Omitting the CPU-END
release compensation fails six expanded visits per order and
one compact visit. Omitting the extra local NOPs in the
earlier RSP launch fails six expanded and two compact visits.
Each expanded order also grades four parked cursor controls.
