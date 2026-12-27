# Graphics scheduling qualification

[Qualification overview](../qualification.md) · [Test documentation](../rdp.md)

## Fixed graphics-yield workspace

ID 381 keeps its live traces at cached address `801FB290` and its polling
state at `801FBF60`. The report copies the traces after device cleanup.
The original NTSC N64 with Expansion Pak, pinned libdragon `e356bf3f56f7`,
direct SummerCart64 USB launch and four neutral controllers ran the
candidate based on `561c782`. Its ROM SHA-256 was
`5297f0898dd6293d4e6bf7942b180829596d5fde2008bfa2c5a2e113dd43dcc7`.
All nine #381 traces were present in the cold batch, two warm `ALL`
batches and three shuffles. The drain tail remained within the original
band. Both warm batches and one shuffle captured the documented #1144
mixed immediate sample. The exact-ROM repeat matched all 1,047 verdicts
from cold startup to warm `ALL`, with zero unexpected results in either
batch and no regressions against `561c782`.

Separate direct cold boots ran #381 before the suite on two manual MODE
ROMs based on the same revision. The original layout failed all three
invocations, with the one-yield drain reaching 383,500 Count. The fixed
layout passed all three within the original band. The validation archive
under the candidate ROM hash retains the full batch comparison and the
isolated MODE controls.

## Preposted graphics at the second VI deadline

The [preposted graphics companion](../rdp.md#preposted-graphics-at-the-second-vi-deadline)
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
[Fixture and decoder](../rdp.md#conditional-second-graphics-yield-under-visible-scanout)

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
[Fixture and decoder](../rdp.md#conditional-second-graphics-yield-under-visible-scanout)

### Audio slots driven by device events

Two direct SummerCart64 NTSC cold boots of ROM
`599818e6a1158af36ee3e1899cd55db786323303cd7f31091881f06d6218962f`
used an Expansion Pak, libdragon `e356bf3f56f7`, and four
neutral ports with the 900-cycle receiver. The relay-command
off intervals were 30.770 and 30.743 seconds. Each boot passed
all 12 reciprocal visits. The four authored END offers and
the final color, depth and guard checks agreed across policies.
The second raw VI spanned +24,748…+25,921 Count after the
initial SP release.

| Prefix and slot policy | Prefix DP minus second VI | Second SIG0 minus second VI | Second yield minus second VI | Second audio release minus second VI | Final SP minus eligibility |
| --- | ---: | ---: | ---: | ---: | ---: |
| Draw, VI | +336,557…+338,941 | +1,733…+2,743 | +10,617…+13,654 | +12,635…+14,976 | +13,756…+17,791 |
| Draw, VI and DP | +335,643…+337,442 | Absent | Absent | +338,268…+339,593 | −326,721…−325,001 |
| NOP, VI | −26,538…−23,797 | +1,727…+2,547 | +10,605…+12,108 | +12,642…+13,541 | +13,788…+16,638 |
| NOP, VI and DP | −26,624…−23,811 | +1,675…+2,501 | +10,569…+12,717 | +12,644…+14,108 | +13,762…+17,074 |
| NOP, short, VI | −26,540…−23,788 | Absent | Absent | +2,125…+3,013 | −11,530…−10,482 |
| NOP, short, VI and DP | −26,628…−23,870 | Absent | Absent | +2,107…+3,051 | −11,521…−10,496 |

The table combines Count brackets across four visits per arm.
The signed rows in the archive retain the individual visits.
In both policies the drawn prefix used the same-END continuation
after its DP acknowledgment. The NOP prefix had already fetched
its entire admitted prefix at that point. An earlier scout with
no continuation stopped with unread commands past the first
FullSync even with linear offers. The scored fixture exports the
continuation and final raw DP as separate observations.

Under lock `6515ba671133`, selected ares passes all arms and
retains the two distinct dispatch paths with the drawn prefix.
Its draw/VI final DP is +624,165…+625,434 Count after the
second VI against +1,094,565…+1,098,330 on console. Selected
Mupen completes final SP before eligibility in all arms and
issues no second SIG0. Its earlier DP is already complete by
the second VI in all arms.

The detached Mupen trial uses cumulative 32-instruction slices
and the previously calibrated taken-branch cost. It yields on
the second slot in all eight long visits, including both
draw/VI-and-DP visits where the console dispatches after final
SP. The trial's drawn prefix asserts DP about 24–27 thousand
Count before the second VI. In the draw/VI-and-DP arm that is
−364,113…−360,240 Count relative to the matched console
samples. The dispatch difference in that arm tracks earlier
DP availability. The two short profiles still
finish graphics before the second slot and issue no second
SIG0. This replay uses the compiled scope observer and the
same paraLLEl-RSP plugin SHA `78cba1525332…` as the title
trial. Its SP workload and audio eligibility rule belong to
this standalone fixture.

| Raw packet | SHA-256 |
| --- | --- |
| Console cold A | `a29c2f9b33d700eba81dce0de7661c9a2b74c6a19dc497a956ea32a0782e186e` |
| Console cold B | `9f5d0b2f0db878e2c335c97849ddd84ac45fbab4b1e2071542198ce8968085d2` |
| Selected ares | `f6a3d018f18721726897af230837f6b0ea3bfd8d3435df3c93c55a3bc1ce6ce1` |
| Selected Mupen | `1d99ef0150f503d1c4c687ae2f2ff68a7c8750f80d3025b0bd0308f682c32934` |
| Mupen with cumulative slices and branch charge | `4bc514aec6a18e59487827ac845308d13d762eef0edcbce16f9cb25abd8c2246` |

The final integrated replay after six full batches passed all
12 arms. Its raw packet SHA-256 is
`f3b591ac6a5df4e66f7a623c959c5fe80d3f1cef1121e3362ffab0f1a84b54b9`.

The archive under the ROM hash retains raw observations,
the signed comparisons, and the complete native build pins.
[Fixture and decoder](../rdp.md#audio-slots-driven-by-device-events)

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
[Fixture and decoder](../rdp.md#transient-depth-at-matched-current)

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
[Fixture and decoder](../rdp.md#reciprocal-scanout-origin-at-matched-current)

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
displayed revision. [Fixture and decoder](../rdp.md#textured-draw-placement-at-matched-current)

#### Textured draw Z modes at matched CURRENT

Two NTSC direct SummerCart64 cold boots with Expansion Pak and four
neutral controllers ran `RUN 1477 z-mode` on ROM
`2c9fbbd6ce52be66c8d6a20e8e376227f25dae1fa44b18cb870dc0e950703b2c`.
Both boots followed 5.030 seconds off. Each boot passed 96/96 arms
and recorded 192 exact, MI.DP-clear CURRENT apertures. The RSP offer
and acceptance ledger, final color and Z hashes, texture source,
guards, and independent interrupt ACKs passed for all three modes.
Both pending bits were set over unread upper commands at the third
release in every arm. The successor promotion and terminal CURRENT
were observed before raw MI.DP. Terminal CURRENT to raw MI.DP
spanned +16,816…+26,823 Count across the matrix.

These signed Count ranges pool both reciprocal visits and both
boots at START+800, relative to the sampled VI edge at halfline
192. Shared-minus-split changes only the depth placement. Each
visible-minus-blank result holds the surfaces and scan origin fixed.

| Other Modes low | Shared minus split, closed H_START | Shared minus split, visible | Visible minus closed, lower origin | Visible minus closed, upper origin |
| --- | ---: | ---: | ---: | ---: |
| `00552078` | +16,304…+17,305 | +17,842…+19,343 | +7,804…+10,615 | +7,599…+10,662 |
| `00552478` | +16,299…+17,102 | +17,632…+19,120 | +7,733…+10,712 | +7,609…+10,403 |
| `00442478` | +16,306…+17,043 | +17,684…+19,127 | +7,800…+10,720 | +7,600…+10,397 |

At the same placements, the Z-mode-bit-only arm minus opaque spans
−677…+810 Count and the full mode minus opaque spans
−1,119…+935. Full minus Z-mode-bit-only spans −733…+831.
The larger positive placement and visibility effects appear in all
three modes. These are bands from the new observer profile.

At START+640 all first-lobe color samples were `B801` and the
untouched guard was `38E7`. The first depth sample was `3800`
or `3900`, with the other two at `3900`. At START+800 the
depth tuples were `3700/3800/3800` or `3800/3800/3800`.
Depth could vary between boots at the same cut and layout.
The raw captures and per-visit signed intervals for matched
CURRENT, successor admission, terminal CURRENT and raw MI.DP are
in `Accu64Validation/runs/2c9fbbd6ce52be66c8d6a20e8e376227f25dae1fa44b18cb870dc0e950703b2c/`.
The plain #1477 profile still passed all 142 arms and 256 exact
apertures. Its sampler, deadline tables and RSP producer retain
their original code and data placement. All 1,047 default outcomes
match main `8f0b80c` in the candidate cold batch, two warm `ALL`
batches and the three prescribed shuffles.

[Fixture and decoder](../rdp.md#textured-draw-z-mode-comparison)

#### Final-row publication after a live second-yield handoff

The original terminal-publication prototype passed all 32 arms in
each of two cold direct SummerCart64 boots. Its archived version 6
packets used test ID 1504. The port uses on-demand #1510 and version
7 so the textured Z-mode version 6 packet retains its existing
format. It keeps the MI-only, CURRENT, color and depth observers
in separate reciprocal visits.

An early port stopped after seven arms. In the large linear depth
visit, the first positive word and raw MI.DP were both observed
between Count 4,942,987 and 4,943,018. The MI reads bracketed the
load and the transition. The ROM now rejects a sentinel load that
is definitely after observed MI.DP and retains both brackets when
the transition and changed value share a sample. The separate
CURRENT visit requires non-overlapping terminal and DP brackets.

The revised ROM from `7a030b3`, SHA-256
`117c113f78e90851f2b3b9ebbefe8715e53f9be2a236626666fa8c14b460d706`,
passed standalone `RUN 1510` with all 32 arms. It used direct
SummerCart64 boot on the original NTSC N64, an Expansion Pak, four
neutral controllers and the same isolated 4 Kbit EEPROM image as
the control. The control ROM was `55c43ec`, SHA-256
`034bed9f41cbb759a0c4c27d2967b5e907babbd86b5786803ca0d8314e6afcad`.

The cold batch and both warm `ALL` batches matched all 1,065
existing outcomes. Both `SHUFFLE 1` runs also matched. The
`SHUFFLE 3735928559` batch reported an unexpected #590 EEPROM
quick-writeback I/O failure (`DIFFERENT 1`) while the new test had
its planned on-demand skip. Every batch retained nine #381
yield-tail observations.

The targeted run after all default batches passed all 32 #1510 arms
with ROM failure mask zero. The final-SP-to-DP brackets were
separated by at least 2,930,234 Count between the large and short
lists, and by at least 30,581 Count between a surface observer
and MI alone. `RUN 1475` matched on all 46 arms and
`RUN 1477 z-mode` on all 96. Full USB text and the three raw
packets are retained under the tested ROM hash. The #1510 raw
packet SHA-256 is
`eb466ee3414574138611c84de9b44125871480ef4af85676a49fffdd59923cf8`.

Stock `main` passed the full shuffle sequence and 20 targeted #590
runs. The same seed puts #590 at position 868 on stock `main` and
position 48 with the new registry. A matched-order control built from
`main` used a skipped dummy #1510 entry and contained no terminal
publication implementation. Its resident instructions and SI overlay
were byte-identical to the candidate's. The only changed legacy overlay
contained the on-demand second-yield probes, which did not run in
these batches.

The matched-order control ROM
`75187386b561e96f5e558ee66a81da6e21e81844600c91524b37797c78d1e813`
reproduced #590 `DIFFERENT 1` at the same seed. All verdicts matched
the candidate by ID through that shuffle. The failure remains in both
transcripts. The exact failed EEPROM exchange was not captured.

[Fixture and decoder](../rdp.md#final-row-publication-after-a-live-second-yield-handoff)

##### Requalification after SI isolation

The rebased candidate `18829c6` and main `e06dfdc` used the pinned
libdragon `e356bf3f56f7`, default build settings and an empty batch
skip list. Independent cold boots used the original NTSC N64, an
Expansion Pak, direct SummerCart64 launch, four neutral ports and the
same isolated 4 Kbit EEPROM image.

| ROM | SHA-256 |
| --- | --- |
| Main | `1c858d400939e187f5f5b443e4566419ad686dab909a156c8dd67471a4c33d3a` |
| Candidate | `1fd641017435c5a253e500718c51977790e6349bcb0c34f9d75fe682049db25c` |
| Explicit archived-order diagnostic with isolated stack | `d7532118f812d2e2ac3b1e0531418f73d93b0b8a9b457e1f2e9c3b169f3b684d` |

All 1,065 existing outcomes matched main in the candidate's cold
batch, both warm `ALL` batches and all three shuffled batches. Each
batch retained nine #381 yield-tail observations. #1510 had its
planned on-demand skip.

The live `LIST` catalogs and the ROM's shuffle algorithm confirmed all
1,066 positions of the candidate's `SHUFFLE 3735928559` against the
archived failing order. The following are one-based positions.

| Registry | #525 | #867 | #590 |
| --- | ---: | ---: | ---: |
| Current main | 634 | 1023 | 868 |
| Candidate and archived order | 26 | 35 | 48 |

#590 completed its writeback at 78,171 Count on the exact candidate
both in the historical shuffle after the warm batches and when the
same order was the first batch from the startup prompt. The explicit
diagnostic replay resolved and logged each of the 1,066 archived IDs
before dispatch and completed #590 at 78,183 Count. Both supplemental
full batches matched all 1,065 existing outcomes. The
[SI isolation fix](si.md#joybus-state-isolation-and-eeprom-first-miss-reporting)
covers the #525 → #867 interaction responsible for the earlier failure.

The first diagnostic, ROM `60da180b…`, reproduced #1153
`DIFFERENT 0x29c0` from the startup prompt and the runtime menu.
Its inlined order-validation buffer increased the runner's stack
frame by 1,048 bytes and moved the #1153 schedule table from
`807f84f0` to `807f80e0`. Moving that diagnostic helper out of
line restored the table address and #1153 passed. The exact candidate
passed #1153 in both historical-order runs. Stock main passed
`RUN 1153` from the startup prompt. The original diagnostic
failures remain in the archive.

On both the post-suite visit and a separate cold boot, #1510 matched
all 32 arms with failure mask zero, #1475 matched all 46 arms and
#1477 Z-mode matched all 96 arms. The validation archive under the
candidate SHA-256 retains the exact ROMs, full USB transcripts, both
sets of raw packets, live catalogs, order evidence and the host
suite. The host suite ran 96 cases, with three skips and no failures.

##### Fixed END schedule table and ROM scoring

The updated candidate `cc1349d`, ROM SHA-256
`38682d1974159b050ea93e53361d918ebcc34d09d2909d7d8e1efa8924dfbbe3`,
used the same original N64, Expansion Pak, direct SummerCart64 boot,
four neutral ports and isolated EEPROM image as the archived main
`e06dfdc` runs above. The SDK and default build settings matched.

All 1,065 shared outcomes matched main in the cold batch, both
warm `ALL` batches and all three shuffled batches. The live
registry reproduced all 1,066 positions of the original
`SHUFFLE 3735928559` order. #590 completed its writeback and #1153
matched with its cached schedule at `80277000` in every batch.

| Targeted run on exact candidate | ROM result | Arms |
| --- | --- | ---: |
| `RUN 1475` | `MATCH` | 46 |
| `RUN 1476` | `MATCH` | 78 |
| `RUN 1477` | `MATCH` | 142 |
| `RUN 1477 z-mode` | `MATCH` | 96 |
| `RUN 1510` | `MATCH` | 32 |

The #1475–#1477 packets identify ROM scoring with bit 1 in the ready
word. Their hardware verdicts agreed with the earlier packet
checks on every captured arm. The decoder still reads the older
captures and retains the cross-run research comparisons.

The shifted-stack diagnostic, ROM SHA-256
`e974b9ecf03704dc0e939eb0d47f2f7cbbc43dcae68fbc62304e6619a87932da`,
increased the runner's frame by the original 1,048 bytes. Its
explicit replay matched all 1,066 archived positions and every
shared outcome. #1153 still used `80277000` and matched. #590
completed its writeback at 78,182 Count.

On the same diagnostic ROM, a separate `RUN 1477 z-mode` flipped
one bit in the first-lobe color guard after measurement. The ROM
completed all 96 arms and recorded `DIFFERENT 0x20`. The raw packet
retains the mutated guard, the arm's error bit and the same result
mask. The host decoder exported the evidence with no local
functional verdict.

The validation archive under the candidate SHA-256 retains both
ROMs, full USB transcripts, packet summaries, the original and
replayed order, stack-frame evidence, host tests and source
patches. The host suite ran 96 cases, with three skips and no failures.

##### CPU halfword read placement and cadence

Two independent NTSC cold boots ran both #1510 profiles using
direct SummerCart64 boot, an Expansion Pak, four neutral controller
ports and an isolated 4 Kbit EEPROM. The power-off intervals were
30.694 and 30.755 seconds.
The scored ROM and archive SHA-256 is
`16f40d4bffd0dd9f3da213222061d86fcc7010e199269dcaec9026b32ba0e21c`.
All 64 cadence visits and all 32 original visits matched on each boot.
The version 9 raw packets, in this order, have SHA-256
`fd362cdafb0011715f7bb715ef7cd55e52882cd72a0e32389d435b4d3d7c53a0`
and `9cfdbfa4ac0d09c39e8482efc94af5511b5fe6623ed38c8035672ee7563b92ac`.

The three physical read addresses are `1ECEEC` for the final color
pixel, `1ECFEC` for the same-2-KiB-row guard and `5ECFEC` for its
remote alias. The guard addresses differ by 4 MiB while preserving
the low address bits and both tagged halfwords. The ROM verifies
both guards and reproduces the original command and surface hashes.
The opening is visible NTSC halfline 192 in every visit and the
final SP snapshot has VI_CURRENT 236 on both boots. The live trace
at `8029B000` and work record at `8029C000` are common to all visits.
The sampler at `801A8000` uses I-cache indices 0–15. The instruction
at `801A80AC` is either `LHU` or the register-only sham. Stack
traffic in the sampler occurs outside the timed gate and reads.

Each signed row subtracts the matching register-only service time
in the same reciprocal visit. The bracket starts at final SP. The
following intervals combine the two visits from both cold boots.
The decoder retains the linear contrasts and absolute milestones
alongside these wrapped comparisons.

| Extent | Cadence | Data read | Terminal CURRENT delta (Count) | Raw MI.DP delta (Count) |
| --- | ---: | --- | ---: | ---: |
| long | 384 | Last pixel | +104,461 to +110,223 | +104,431 to +110,607 |
| long | 384 | Same-row guard | +104,823 to +110,589 | +105,186 to +110,591 |
| long | 384 | Remote guard | +62,491 to +69,095 | +62,476 to +69,095 |
| long | 1536 | Last pixel | +16,930 to +24,593 | +18,441 to +26,121 |
| long | 1536 | Same-row guard | +18,436 to +26,137 | +18,556 to +26,136 |
| long | 1536 | Remote guard | +6,288 to +13,872 | +7,657 to +13,868 |
| short | 384 | Last pixel | +33,050 to +39,189 | +33,029 to +39,182 |
| short | 384 | Same-row guard | +33,386 to +39,098 | +33,363 to +39,096 |
| short | 384 | Remote guard | +19,662 to +24,536 | +19,643 to +24,537 |
| short | 1536 | Last pixel | +4,652 to +10,798 | +3,085 to +10,785 |
| short | 1536 | Same-row guard | +3,159 to +10,786 | +3,070 to +10,801 |
| short | 1536 | Remote guard | +16 to +7,729 | -1,537 to +7,696 |

For the fast wrapped visits, the same-row minus remote raw MI.DP
interval is +38,817 to +44,879
Count for the long extent and
+10,745 to +16,815
for the short extent. The two local reads have similar costs. The
remote read also costs time, and the faster cadence increases the
penalty at all three addresses. Terminal CURRENT shifts along with raw
MI.DP. Both events retain their own brackets, as do color visibility
and pre-ACK MI.DP. The separate word addresses and the restored
original image give this comparison the same raster workload.

The pinned ares replay uses reference build
`9542853446da3f5ed1c0e40a0154fb8f0760cc0cd378afffe758f6aef4b34526`
under lock `d689a213eab573c0da41e1e88065dbcec6d59cb06f7f96eb4a7925282f7bd8bb`.
The detached halfword debit executable has an option-off packet
byte-identical to the selected replay. Their shared packet SHA-256 is
`3f0d17f48a90e3d2e6a28971524fbdfb786087fcf83706d1f0e180f72f277c87`.
The selected build's fast long wrapped pixel effect is
-2,927 to +1,727 Count.
The enabled debit gives +55,737 to +60,570
Count at the pixel, +55,736 to +60,573
at the same-row guard and +55,735 to +60,571
at the remote guard. All three remain within the same timing envelope
in the trial. The trial packet has SHA-256 `7654129b7dc074c466096fbd30432ccb569431c76d1a72b3025393f9442ac39a`.
The raw data retain the absolute deficit, the placement discrepancy
and the post-ACK color sample if the observed pixel still has its
initial value at the IRQ aperture.

The archive includes the tested cartridge, exact native relinks,
physical and native packets, signed comparisons, and layout proof.
[Fixture and decoder](../rdp.md#cpu-halfword-read-placement-and-cadence)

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
[Fixture and decoder](../rdp.md#transient-depth-at-matched-current)

## Shaded offers with depth rejection and relocated depth

The #1433 narrow-long profiles retain the same two 0D lobes, four RSP
END values and scalar work. They cross the image-read and Z mode bits
with two clear values at each placement. The original depth image is
at `1BF820`. The alternate is at `5BF820`. Both use color at `1AF020`,
blank H_START, and the original NTSC halflines 114 and 242.
The visible #1433 and non-streaming #1132/#1160 cases remain independent.

Both lobes publish color and depth after the far clear. With the near
clear the Z-tested draws reject and both lobes retain the primed words.
Without Z, both clears produce the same color and leave depth intact. The full surface hashes
and the two lobe witnesses agree with those outcomes for both linear
and wrapped offers. SP and DP acknowledgments have separate checks.

Moving the depth setup into the initial inline build changed the CPU
observer's early polling cadence. Exact main measured early
terminal-adjacent poll openings as close as 252 Count, while the inline
depth variant opened them 348 Count or more apart. Both builds used
the same RSP producer and timed display list. The isolated polling
function restores the original observation cadence. The old RSP offer
profiles retain their original timing bounds.

Two direct SummerCart64 NTSC cold boots of ROM
`fe2292636584962d224dc8a97c767057e6f78d645c4b3eee3b0664cd9b8e1bc0`
with Expansion Pak completed 48 visits per profile in reciprocal order.
Every matched release-age bracket intersected. For the linear layout
at halfline 114, relocating depth changes the signed image-read-on
minus image-read-off penalty by the following amounts in Count.

| Clear and Z state | Final END to terminal CURRENT | Final END to raw MI.DP | Terminal CURRENT to raw MI.DP |
| --- | ---: | ---: | ---: |
| Far, Z enabled | −26,986…−18,591 | −29,029…−20,650 | −7,477…+2,363 |
| Near, Z enabled | −32,704…−23,065 | −33,471…−23,015 | −4,656…+3,639 |
| Far, Z disabled | −2,311…+2,051 | −2,050…+2,026 | −2,852…+3,085 |
| Near, Z disabled | −2,056…+2,311 | −2,028…+2,048 | −3,083…+2,851 |

The clear alone shortens final END to raw MI.DP by 82,611–88,739
Count in the original placement with Z enabled. Its change to the
image-read penalty spans zero. The resolved placement dependence
with Z enabled survives rejection and is visible at terminal CURRENT.
The corresponding post-CURRENT interval overlaps zero.

On the scored ROM under lock `46208f0456a3`, ares build
`65ad8d4d9d1f` and Mupen build `dee96091d4db` each complete 192
visits with matching surfaces, guards and ACKs. Both miss the timing
score on all four profiles. For line 114 linear, ares measures
+51,004…+54,672 Count of image-read cost with Z and original far depth.
Its Z-enabled placement effect spans zero in every visit. Mupen's
image-read and placement contrasts span zero. Its RSP offer log
retains all four values, while the CPU misses the first END in
every visit and observes neither pending latch in the wrapped visits.

The exact ROM, component pins, boot receipts, USB transcripts,
functional witnesses and signed per-visit comparisons are in
`Accu64Validation/runs/c3ba746af2daa02782f0fd9b804e18389feb30fe53423a9f6cd3bc4d98cb7b0d/`.

[Fixture and decoder](../rdp.md#shaded-0d-depth-rejection-and-placement-controls)

### Reciprocal color and depth placement

The narrow-long 0D test crosses color `1AF020` or `5AF020` with
depth `1BF820` or `5BF820`. All four placements keep the original
display list addresses and hashes, RSP work, blank H_START, and
near/far and Z-off controls. The original NTSC N64 had an Expansion
Pak, direct SummerCart64 boot, four neutral controllers, and a
dedicated 4 Kbit EEPROM.

Two independent direct boots calibrated the four new profiles in
opposite order. The scored ROM completed all 384 visits with the
same expected render witnesses, guards, END logs, and separate SP
and DP acknowledgments. At halfline 114 in the linear image-read-on
and Z-on arm, the scored capture gives these signed differences
from both surfaces at the original addresses. All three visits
entered each comparison with overlapping release-age and final-END
brackets.

| Placement | Clear | Final END to terminal CURRENT | Final END to raw MI.DP | Terminal CURRENT to raw MI.DP |
| --- | --- | ---: | ---: | ---: |
| Color raised | Far | −50,425…−45,683 | −51,454…−47,733 | −4,251…+1,174 |
| Depth raised | Far | −49,905…−45,684 | −50,933…−46,715 | −4,251…+1,178 |
| Both raised | Far | −2,331…+1,425 | −2,336…+1,421 | −2,211…+2,201 |
| Color raised | Near | −31,727…−24,082 | −31,726…−25,110 | −3,226…+2,202 |
| Depth raised | Near | −31,724…−24,088 | −31,725…−25,113 | −3,226…+2,201 |
| Both raised | Near | −2,543…+1,434 | −2,439…+1,529 | −3,225…+3,224 |

Raising either surface alone speeds terminal CURRENT in this arm.
Raising both returns the signed intervals to overlap with zero.
With Z off, the placement contrasts at this cut span zero. The
near/far effect is smaller when exactly one surface is raised.
These measurements describe the tested relative placement. The
physical address decode remains open.

Staged ares `e9253a6` under lock `46208f0456a3` completed all 384
visits per variant on the exact scored ROM. The detached FullSync
depth-retention trial gives a near-minus-far terminal interval of
about −104,233…−99,949 Count at each placement. The placement
intervals span zero with retention off and on. Both variants
report BAD_TIME on all eight profiles.

The validation archive
`28ce9a4014fd121a1f5c3735ee9f6fe916915e295469f58b451e8878ec55cb9d`
contains the ROMs, hardware and native packets, and paired comparisons.
All 1,072 default verdicts were stable across scored cold startup,
two warm runs, and three shuffles. The current main cold baseline
reproduced the documented #1431 timing variance. An earlier #1433
scout crossed the original far profile's timing band with matching
cursor and render witnesses. The unchanged-main scoped replay and
the scored post-batch replay passed that profile. The original
#1433 timing bands are retained.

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

[Fixture and decoder](../rdp.md#incremental-rsp-end-offers-under-scanout).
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
[Fixture and decoder](../rdp.md#matched-post-yield-dpc-wrap-checkpoint)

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
[Fixture and decoder](../rdp.md#vi-scanout-across-a-pending-rdp-wrap)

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

[Fixture and decoder](../rdp.md#long-mapped-rdp-tail-after-final-sp)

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
[Fixture and decoder](../rdp.md#mapped-rdp-backlog-before-the-first-graphics-yield)

## CPU and SP arbitration during a mapped textured list

Two independent direct SummerCart64 cold boots on an original NTSC N64
with an Expansion Pak passed all 160 JRA1 visits per boot on scope ROM
`58430b8b3bab5ef43a055c6b25e9e4060756eab802201e7b636cd1ebafa0e176`.
Every arm sampled CURRENT at START+0x1b8 with status `0x160` and
raw MI.DP clear. SP issued 20–25 Count before the first CPU load
in SP-first arms and 47–53 Count after it in CPU-first arms.
Of the 40 four-arm cohorts per boot, 23 and 20 had intersecting
opening and issue brackets. Of those, 15 and 11 also matched all
END acceptance brackets. At the early SP_STATUS cut all 16 active
visits per boot showed BUSY. The separate DRAM_ADDR cuts saw 0,
128 or 256 bytes of progress. Final payload, surface and IRQ ACK
guards passed in both captures.

The following quiet CPU-first cohorts intersected for both boots.
Values are signed CPU burst durations in CP0 Count. The three
columns for each boot are CPU-only, SP-only, and the interaction
`both - CPU only - SP only + neither`.

| SP source and visit | Cold A CPU | Cold A SP | Cold A interaction | Cold B CPU | Cold B SP | Cold B interaction |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Near, forward | +1315 | 0 | −6 | +1266 | +2 | −6 |
| Remote, forward | +1268 | 0 | +39 | +1266 | 0 | +45 |
| Near, reverse | +1264 | 0 | +45 | +1268 | 0 | +38 |

The remote forward cohort qualifies for CPU openings. Its later
END schedule lacks a four-arm intersection on both boots. For
the near forward cohort, terminal CURRENT interaction intervals
are −545…+549 and +223…+1311 Count. Raw MI.DP intervals are
−275…+787 and +490…+1556 Count. The terminal observer samples
at 256-Count intervals. The two earlier captures used a C recorder
with live per-visit writes and an earlier SP ACK. Their reverse
remote CPU-first cohort gave a roughly +297,000-Count raw DP
interaction. That delay disappeared on both boots of the final
register-only terminal recorder with the SP ACK deferred. The
archive retains both layouts and the original raw packets.

Both pinned native stacks passed all 160 functional visits. Ares
`d1a991e3` opened at START+0x1b8 with status `0x168`. Both
native stacks had advanced the full 320 bytes at every early
active DRAM_ADDR sample. Mupen's opening CURRENT was START+0x1940,
which prevents a like-for-like terminal service comparison at the
physical aperture. Device/component hashes and the signed rows are
in the ROM-indexed archive under
`Accu64Validation/runs/3b6103c75b0e3687c567b5405ea639774c1d63dcd71aaaf3fc728c86973fb91d/`.
[Fixture and decoder](../rdp.md#cpu-and-sp-arbitration-during-a-mapped-textured-list)

### CPU-origin SP DMA progress

Two direct SummerCart64 cold boots of JRA2 scope ROM
`896a495811fbdac4e0ea4cda0899cf36d5cec778644c0c54ae558df3656446ea`
each passed 192 visits with the original NTSC Expansion Pak setup.
All 96 live/parked pairs per boot intersected in actual Count
brackets. Opening CURRENT was START+0x1b8 with status `0x160`
in live visits and START+0x28 with status `0x0a8` in parked
visits. The JRA1 RSP image, cached load PC `0x801a4434` and
CPU RD_LEN PC `0x801a445c` were verified against the earlier
ROM. JRA2 changes the tap delay immediate and adds 12 Count
to the scheduled RD_LEN delay at the remote position.

| Programmed cut | Actual register bracket, Count after RD_LEN | Cold A | Cold B |
| --- | --- | --- | --- |
| +30 | +34…+52 | 8/8 BUSY. Cursor +128 or +256 | 8/8 BUSY. Cursor +128 or +256 |
| +45 | +49…+66 | 8/8 BUSY. Parked cursor final 4/4, live 2/4 | 8/8 BUSY. Parked cursor final 4/4, live 0/4 |
| +60 | +64…+81 | 5/8 BUSY. All cursor and LEN taps terminal | 6/8 BUSY. All cursor and LEN taps terminal |
| +75 | +79…+96 | 1/8 BUSY. All cursor and LEN taps terminal | 0/8 BUSY. All cursor and LEN taps terminal |
| +90 | +94…+112 | 0/8 BUSY | 0/8 BUSY |
| +120 | +124…+142 | 0/8 BUSY | 0/8 BUSY |

At +45, signed live-minus-parked cursor advances for the near
position were −64 and −192 bytes on cold A and −64 and −64 on
cold B. The remote position gave 0 and 0 on cold A and −64
and −64 on cold B. Comparisons are within position and visit.
The +60 cursor, LEN, and STATUS reads come from independent
visits with overlapping brackets. Cold B's remote forward parked
visits have intersecting issue brackets and distinct read windows.
RD_LEN read terminal `0xff8` at +34…+51 and STATUS still read
BUSY at +64…+79. Cold A read `0x38` at the earlier cut and
had already cleared BUSY at the later cut. The raw brackets retain
this variation. All late
taps settled at +1,972…+1,995 Count near and +1,960…+1,982
remote. The last DMEM word returned the new tag even at
the first cut, with +34…+95-Count brackets for the nominal +30
visits. Those reads could wait for local memory before returning.

The selected ares `d1a991e3` and Mupen `6e9df75f` stacks under
lock `3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
passed all 192 guest arms. Both exposed +320 and LEN `0xff8`
at every tap, including +30. Ares reported idle throughout.
Mupen retained BUSY at +30 and reported idle from +45. Ares
matched the hardware opening cursor. Mupen opened at
START+0x1940 on its live arms. The archive preserves that
difference alongside the Count-matched register values.

Physical and native packets, byte comparisons, ROM and ELF are
under `Accu64Validation/runs/1a7ec477cb13e30e0293f7771f107d1475024544896ac95f311c61d9d0e78440/`.
[Scope and decoder](../rdp.md#cpu-origin-sp-dma-cursor-and-retirement)

### CPU refill prefixes after the early tap

Scope ROM
`7156f93438eab47e8cb9a60a4f1b38735f10fd25a0fb33d7c2c7dc0339860860`
ran on three independent cold direct SummerCart64 NTSC boots
with an Expansion Pak. Each boot completed all 360 arms at opening CURRENT START+440.
The verified JRA1 sampler starts at `801A4000`, the first CPU LW
is at `801A4434`, and the SP RD_LEN store is at `801A445C`.
The post-tap train starts at `801A41EC`. The full quiet train,
the terminal sampler and the resident RSP image have the same
instruction bytes as the archived JRA1 ROM. Surface hashes and
the accepted command bytes agree across the original and new
scopes.

Table entries are the post-tap signed interaction, in Count.
The quiet prefix arms keep the original early observer listed
in the profile. Each number uses intersecting write, CPU, beam
and early-tap brackets in its own four-arm cohort. A dash is an
unmatched opening. Full per-arm timings and unmatched visits
are retained in the packet.

| Profile | Cold boot | 1 | 2 | 4 | 8 | 47 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Forward remote quiet | A | +3 | — | +49 | — | +86 |
| Forward remote quiet | B | +2 | +11 | +12 | +1 | — |
| Forward remote quiet | C | +6 | +14 | +12 | +1 | +44 |
| Reverse near CURRENT | A | +1 | +13 | — | +5 | +62 |
| Reverse near CURRENT | B | — | +8 | +9 | +13 | 0 |
| Reverse near CURRENT | C | +12 | +4 | +9 | +7 | +60 |
| Forward near quiet | A | +7 | +4 | +16 | +7 | — |
| Forward near quiet | B | — | +13 | +16 | +5 | +44 |
| Forward near quiet | C | −3 | +13 | +15 | +17 | — |
| Reverse remote quiet | A | +1 | +13 | +11 | +3 | +44 |
| Reverse remote quiet | B | — | +13 | +13 | — | +41 |
| Reverse remote quiet | C | +2 | +11 | +13 | −1 | +43 |

The reverse near CURRENT comparison had signed costs of +57
and −13 Count across loads 9–47 on A and B, respectively.
Both comparisons also match across the two prefix lengths.
The same load interval contributes +44 in reverse remote quiet
on C and +39 in forward near quiet on B. Both comparisons also
meet the common-opening check across their two prefix lengths.
The forward remote quiet second load contributes +9 on B and
+8 on C. Its 47-load result reaches +86 on A and +44 on C.
The former lacks a matched eight-load quartet and the latter
has distinct skew brackets at the eight- and 47-load cuts.

In the two target profiles, independent combined CPU+SP taps
read the public cursor at source+320 after one load while
SP_STATUS still reported BUSY. For the forward remote
profile the BUSY and two-load idle apertures were +62…+79
and +95…+113 Count from the original offer. For reverse near
CURRENT the one-load BUSY tap was +69…+97. At two loads
the A/B status taps were idle at +106…+123, while C still
reported BUSY at +100…+117. All three reverse near cases
sampled idle after four loads. These are independent read
visits. The phase-paired eight-load status taps for the +57
late contribution on A and +44 on C were already idle.

The cold parameter-4 holdout completed 160/160 arms with the
same sampler and gave +40 in forward remote quiet and +42
in forward near quiet. Its reverse near CURRENT quartet missed the opening-skew match. The variability in the near
quiet profile appeared in this holdout as well. This scope
reports the raw variation in the signed interaction.

Selected ares and Mupen64Plus both completed 360/360 visits.
Ares opened at START+440 and Mupen64Plus at START+6464.
Ares stayed within two Count and Mupen64Plus was zero in
matched post-tap interaction.
The original parameter-5 profile also completed 192/192 arms
on the same Mupen64Plus stack. The archive retains exact ROMs,
ELF, raw console packets, native receipts under lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`,
and the Count-bracketed comparisons. Find them under
`Accu64Validation/runs/56727ae311451c3c9227a200bc008efc1d74d93f9621d97fca32292e830c70b1/`.
[Scope and decoder](../rdp.md#cpu-refill-prefixes-after-the-early-tap)

### CPU refill tails with later RDP offers held back

Two independent cold direct SummerCart64 boots of scope ROM
`8def94447143517329d4a91905f3d992233a758c93625c7467f384c3fcde2000`
completed 384 visits each on NTSC with an Expansion Pak. The
CPU sampler, terminal sampler and RSP producer images match
the archived JRA3 bytes. The mapped command checksum remained
`333EF487` and the final color and Z hashes were
`3F4095F7/96F24D65` in both backgrounds.

In archived JRA3, the next RSP release for these prefix
lengths was at least 5,139 Count after CPU close. The new
profile defers both later ENDs by another 4,096 Count and
verifies the held END after the CPU window. On both new
boots the next release was 9,259–10,654 Count after CPU close.
The table compares the signed CPU × SP interaction across
loads 9–47, using the reverse visits with common pre-cut
apertures across both backgrounds and boots. Values are Count.

| Profile | Live A / B | Parked A / B | Live minus parked A / B |
| --- | ---: | ---: | ---: |
| Remote, quiet early tap | +20 / +24 | 0 / −5 | +20 / +29 |
| Near, CURRENT early tap | −41 / −66 | −2 / +4 | −39 / −70 |

The live CURRENT taps all read START+440 at loads 8 and 47,
leaving 20,432 bytes unread. The parked taps all read the
held setup END at START+40. SP was idle after load 8 in
every combined CPU-refill and DMA status visit, including
the phase-matched remote quiet visits on both boots. The
warm-CPU active-SP controls still reported BUSY at load 8.
All load-47 status visits were idle. The remote quiet contrast
persists with public CURRENT stationary and both later ENDs
held back. These samples leave internal raster progress
unresolved.

Both pinned engines completed all 384 visits. Ares retained
START+440 and measured zero for both matched remote quiet
comparisons. Mupen64Plus measured zero in its matched live
and parked comparisons and opened at START+6,464 in the
live range. The archive for scored ROM
`c562fec44379d765b2230812d6a13526940a8473a09f76ffa0fa20eebff09efa`
retains both scoped boots, signed intervals, separate CURRENT
and STATUS taps, and native receipts under lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
[Scope and decoder](../rdp.md#cpu-refill-tails-with-later-rdp-offers-held-back)

### Raster publication while later END offers are held back

JRA5 on direct SummerCart64 completed all 512 visits on each of
two independent cold NTSC Expansion Pak boots. The first mapped
list keeps checksum `333EF487` and the JRA4 surface addresses.
The original CPU load, RSP END producer, terminal observer and
delayed release schedule remain in use. The original JRA4 scope
passed all 384 visits on a separate cold boot of the extended ROM.
Cold Default and warm ALL each passed the 1,086-row suite.

The live CURRENT taps all read START+440 at both prefix closes
with 20,432 bytes unread. The table shows written words per cut,
on each cold boot, from separate color and Z visits.

| Surface word | Live after 8 | Live after 47 | Parked after 8 / 47 |
| --- | ---: | ---: | ---: |
| Interior color and Z at (20,12), each | 16/16 | 16/16 | 0/16 / 0/16 |
| Color and Z at (20,16), each | 0/16 | 8/16 | 0/16 / 0/16 |
| Lower Z at (20,20) | 0/16 | 0/16 | 0/16 / 0/16 |
| Untouched Z at (0,16) | 0/16 | 0/16 | 0/16 / 0/16 |

Both halves of the row-16 markers changed from the prefill
to `FFC1FFC1` for color and `30003000` for Z. The positive
read brackets span +2,929…+3,051 Count from accepted first END.
Every positive visit follows the longer miss train. Both cold
boots share six same-key row-16 comparisons with intersecting
read apertures and companion CURRENT. Three reproduce
publication during the interval, two color and one Z.
The complete packet retains the negative reads, settled values,
quiet timing and deferred END brackets. The new quiet live
8-to-47 comparisons have disjoint exact cross-boot apertures.

Both pinned reference stacks completed all 512 visits under
lock `3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
Ares held CURRENT at +440 but still read clear on both row-12
markers, including three phase-matched interior comparisons
against each physical boot. Its late row-16 reads all precede
the physical positive apertures. Mupen64Plus opens the live
range at +6,464 and already reads the row-16 markers as written
at the 8-load cut.

The exact scoped ROM is
`928c46534f6d212f57ff9bb65da12c3ee148361310b918c2365158ab1fef5ec7`.
Scored ROM archive
`861efc785e385fb48cde348f3a8a5998924f49ab6a9d996b3d1df5bd6ce90400`
retains the marker sweeps and both exact cold packets.
[Scope and decoder](../rdp.md#raster-publication-while-later-end-offers-are-held-back)

### Publication by age in the first held range

Two independent direct SummerCart64 NTSC Expansion Pak boots
each passed all 792 JRA6 visits. The first drawing range,
surfaces, visible VI and later END schedule match JRA5.
The measured list retains checksum `333EF487`. The original
CPU, terminal and RSP image bytes are unchanged. A separate
cold boot passed all 512 original JRA5 visits on the same ROM.
Cold Default and warm ALL each passed all 1,086 rows with
zero changed verdicts or unexpected skips.

The first two ages can catch CURRENT advancing toward +440.
From the nominal +320 cut through +4,608, every independent
CURRENT read is START+440 with 20,432 bytes unread. All held
END reads retain the first range, raw MI.DP is clear, and
both later offers follow the timed window.

These are age brackets in Count from accepted first END for
observations shared by the two boots. Each color and Z marker
has its own visit. The quiet arms execute no post-acceptance
CPU refill train or SP DMA.

| Sample row | Last shared clear color and Z read | First shared changed color read | First shared changed Z read |
| --- | ---: | ---: | ---: |
| 12 | +322…+395 | +482…+538 | +482…+531 |
| 16 | +2,019…+2,075 | +2,115…+2,176 | +2,115…+2,175 |
| 20 | +3,427…+3,503 | +3,602…+3,659 | +3,602…+3,873 |

Both halves of the touched Z words read `30003000` and settle
to `19301930` after the later lists. The untouched Z word
stays clear. The quiet frontier progresses across the three
rows with CURRENT held. Row-20 Z varies between reciprocal
visits at nominal +3,600.

Each boot sees BUSY in all 44 independent DMA status visits.
At nominal +3,600, row-20 color is written in the quiet arm
and clear in the DMA arm for both reciprocal visits on both
boots. Their joint issue-age brackets overlap near +3,603 to
+3,630, and independent CURRENT remains +440. Row-20 Z has
the same state contrast in one reciprocal visit per boot.
The captures retain both the later positive reads and the
unchanged guard, full surface hashes and terminal IRQ/ACK.

Both locked references completed all 792 functional visits
and failed the quiet frontier check. Selected ares holds
CURRENT at +440 and still reads clear at 4,608 for all six
markers. Mupen advances through the held list during these
cuts, with CURRENT already beyond +440 at the first cut.
Both reproduce the settled output guards. Exact native
receipts use lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.

The scoped ROM is
`542f384262e0f53f642d361968df294a3fbe53987cd615a7715d97159625250d`.
The archive for scored ROM
`74a1c3cc38852466ccffe55d27108d4cc75038205989c1665349494980379fee`
retains both cold packets, the original JRA5 holdout and the
independent CURRENT and SP STATUS comparisons.
[Scope and decoder](../rdp.md#publication-by-age-in-the-first-held-range)

### Two color words in one held triangle row

Two independent SummerCart64 direct boots on the original NTSC
Expansion Pak console each passed 800 JRA7 visits. Each visit takes
one uncached read after first END and before the deferred offers.
The row-16 sites at x20 and x72 are physical `001C5848` and
`001C58B0`. Separate visits read each site, a same-row untouched
guard, and CURRENT. All four observers
share a launch and issue aperture at every age on both boots.
CURRENT is START+440 with 20,432 bytes unread and raw MI.DP is clear.

The paired width control moves the first triangle's right edge,
reducing its nominal width from 92 to 76 pixels. Both sites are still
covered. The list checksums are `333EF487` and `905D7487`, and the
settled color/depth checksums are `3F4095F7`/`96F24D65` in both arms.

| Nominal width | First changed x20 read | First changed x72 read | Signed x72 minus x20 transition |
| --- | ---: | ---: | ---: |
| 92 | +2,035…+2,098 | +2,250…+2,319 | +145…+284 |
| 76 | +1,892…+1,945 | +2,140…+2,192 | +187…+317 |

Read brackets are in Count from accepted first END. The signed
differences propagate uncertainty from the last clear and first
changed reads in each reciprocal visit. Narrowing the first triangle
advances the left transition by 84–223 Count and the right by 51–179
Count in the paired brackets. Every changed sample is `FFC1FFC1`
from clear `294B294B`. No sampled word mixed old and new halfwords.
Across boots, all 800 corresponding apertures overlap and 795 agree
on the raw tapped value.

Both references under lock
`c17c35d4086ef70a9c893aa24337eeb21c0446a7c467d051fa61a08a499fbedd`
complete all 800 functional visits. Selected ares holds the cursor at
+440 and returns both words clear throughout. Selected Mupen advances
beyond +440 and returns both words written from the earliest cut.
The detached ares row-publication fit holds +440 and produces both
states, with both sites always in the same state at matched cuts.
Hardware has left-written/right-clear at 109 of 200 original-width
cohorts and 70 of 200 narrow-width cohorts across the two boots.

The scoped ROM is
`e272fdfef497113f3896e170b76b897678a41fa9f6b569181c0bfa3817098086`.
The archive for scored ROM
`9b80c3eaae0748873eaa24d3cf1781809d577066ccde48ec8e2be4e2e79b75c4`
retains the separate 792-visit JRA6 holdout, both JRA7 boots, both
selected native packets and the detached comparison. It includes
handoff revision
`179ddf80491a61113e457079c5105e1d218f8370a95b3a6f33f19c52ef4fed7c`.
[Scope and decoder](../rdp.md#publication-at-two-sites-in-one-held-row)

### Absolute JRA7 timing and the late-row SP comparison

The absolute comparison uses the two original JRA7 cold packets
and the last-clear to first-changed intervals in each reciprocal
visit. Both console packets and the detached fitted prototype pass
all eight absolute checks. Two earlier aligned-word prototypes pass
the guest's ordering check but are early at all eight absolute sites.
Their original-width right transition is 171–332 Count early,
including the uncertainty in the hardware and candidate brackets.

Two new NTSC Expansion Pak direct SummerCart64 boots each pass all
480 JRA8 visits with matching final color and depth hashes
`3F4095F7` and `96F24D65`. Each boot has 44 matched active/quiet
apertures with CURRENT at START+440 and 20,432 bytes unread.
The +3,528 Count cut straddles the transition between halflines 198
and 200 across its independent visits. Its raw reads are retained.

At the programmed +3,600 Count cut both reciprocal visits on each boot
see quiet row-20 color `FFC1FFC1` and DMA-arm color `294B294B` for both
offer leads, with matching read openings at +3,604…+3,621 relative to
the first accepted END. The actual SP offer-to-read issue is
28–34 Count for the 32-Count lead and 75–81 for the 80-Count lead.
Separate SP_STATUS visits show BUSY for the first lead and idle
for the second. At +3,808, both arms read `FFC1FFC1` color and
transient Z `30003000` on each boot. The per-visit signed color and
depth transition intervals overlap zero.

Both sealed engines under lock
`e33130f431bcfc82c88439e9e97afce46dd2ae843200f3cfd53e4a0f0c3d7440`
pass the 480 functional visits. Ares has a matching held aperture
at +3,600 but still reads both words clear in both arms. Mupen
advances CURRENT beyond the held +440, so its packet has no comparable
publication interval.

The JRA8 scoped ROM is
`e3a3637616e03a0bb36660fa882ecf3eb6690fe00bb08fe223762baae7f5001b`.
The archive for regular ROM
`2b5946b848e16cb10fdc6e692d910b82a78633239609247dfae10cf4d7d14957`
retains the exact ROM, elapsed Count comparisons and raw packets,
including both JRA7 source packets and negative controls. The handoff
revision is
`5f44c61285ec6d067c152195badb3118ed2cadc2e7154d3933fc77cac058a9e5`.
[Scope and decoder](../rdp.md#late-row-with-an-independent-sp-dma-offer)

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

[Fixture and decoder](../rdp.md#long-post-sp-tail-with-far-and-near-depth-clears)

### Long preloaded-texture crossover

Two independent original NTSC Expansion Pak direct SummerCart64
boots of scope ROM
`433d28d54c21461eba5f5a0dfc46c011f761a3d0d99c8d56c7b7a25133a346d8`
passed all 32 DTP1 visits and two warmups per boot. All eight
quartets per boot had intersecting setup END, RSP release and
final SP brackets. Both treatments start with the two TMEM slots
seeded. The streamed and resident command hashes are `333ef487`
and `2c683a87`, respectively. The normalized shape, matched
framebuffer and Z hashes, full list length and ACK witnesses
all passed.

The table gives Count envelopes of signed intervals formed
within each qualified quartet. Negative texture deltas indicate
earlier completion with preloading. The interaction subtracts
the far texture delta from the near texture delta.

| Halfline and event from final SP | Preloaded minus uploads, far | Preloaded minus uploads, near | Interaction |
| --- | ---: | ---: | ---: |
| 192 terminal CURRENT | −7985…−6860 | −7728…−6349 | −867…+1380 |
| 192 raw MI.DP | −7724…−6868 | −7723…−6356 | −854…+1108 |
| 416 terminal CURRENT | −8241…−6607 | −7474…−6349 | −611…+1637 |
| 416 raw MI.DP | −7980…−6869 | −7214…−6355 | −344…+1368 |

Two earlier cold boots used each visit's RAW destination as its
live recorder. Both measured a slowdown of +39,607…+40,488 Count
to terminal CURRENT for the preloaded far arm in the third
halfline-192 quartet. Its cursor was already 240 bytes behind the
streamed arm at the first fixed cut. The slowdown disappeared
on both boots with the fixed live recorder. The archive retains
the earlier layouts and their complete packets.

Selected ares `d1a991e3` and Mupen `6e9df75f` under lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
passed all 32 functional visits in their final replays. Both
selected stacks' texture-effect and interaction intervals
included zero at the terminal and raw-DP edges. These replays
use the selected components. The retained renderer trials for
the original #1486 measurement are separate.

The ROM-indexed archive under
`Accu64Validation/runs/eae3f7a872354f1efececf5fac1abe34235ac01b5de64ccf28f6977cc2eb92f8/`
retains every quartet and the separate CURRENT-to-DP tail.
[Scope and decoder](../rdp.md#long-preloaded-texture-control)

### First-half resident texture in the long post-SP tail

Two independent NTSC Expansion Pak direct SummerCart64 boots of
DTP2 each passed 32 trials and two warmups. All eight quartets
per boot shared an actual END, SP release and final SP aperture.
All 32 corresponding visits matched launch apertures across
boots. Both arms prime the first texture at the original TMEM
address. The original command hash is `333EF487`. Replacing
only the 40 first-half LoadBlocks produces `12AC9487` and the
same canonical command fingerprint, 59,568-byte range, depth
and color hashes, texture source checks and surface guards.

Values below are resident minus original within each matched
quartet. Terminal and IRQ intervals are in Count from final SP.
The DPC_TMEM column subtracts the bracketed pre-launch baseline
from the bracketed post-completion read in each arm.

| Halfline | Depth clear | Terminal CURRENT | Raw MI.DP | DPC_TMEM ticks |
| --- | --- | ---: | ---: | ---: |
| 192 | Far | −4,404…−2,770 | −4,142…−2,775 | −1,444…−1,362 |
| 192 | Near | −4,145…−3,022 | −4,395…−3,031 | −1,682…−1,288 |
| 416 | Far | −4,402…−3,532 | −4,394…−3,282 | −1,440…−1,366 |
| 416 | Near | −4,401…−3,024 | −4,395…−3,284 | −1,448…−1,220 |

CURRENT agrees at final SP and at the first two fixed cuts.
At +1,048,576 Count the near resident arm has fetched 240
more bytes at both halflines. The far arm is 0–160 bytes
ahead at halfline 192 and equal at 416. The signed depth
interaction and the separate CURRENT-to-IRQ tail intervals
include zero. The measured upload effect is about 4,000 Count
within a roughly 2.616-million-Count far raw-DP interval.

Both pinned native stacks complete all 32 functional visits
with matching launch apertures. Both read zero TMEM counter
increments and return terminal and raw-DP contrasts spanning
zero, producing only timing and counter contrast flags
(`0x1100`). Selected ares still reports 1,940,183–1,940,495
Count from final SP to raw DP in the original far arm. The
selected lock is
`e33130f431bcfc82c88439e9e97afce46dd2ae843200f3cfd53e4a0f0c3d7440`.

The scoped ROM is
`0541795d7391832184f7c797a4b9913c8081e60d7e169e47664a8b51fba9d554`.
The archive for scored ROM
`d125add5309d57e78f28b93ced5869f82182bd6fa65bd9b16fb1fc08b4a3de29`
includes handoff revision
`d987dadb5b88c18a0359adefe012978153b46625a143e2bf34abbd081b2f30dc`.
[Scope and decoder](../rdp.md#first-half-resident-texture-control)

### Reciprocal color and Z placement in the long textured tail

Two independent NTSC Expansion Pak direct SummerCart64 boots of
DTP3 each passed 64 trials and two warmups. All 16 reciprocal
sweeps shared the measured END, SP release and final SP apertures,
with corresponding sweeps also intersecting across boots. The
full-upload DTP2 treatment retains 80 LoadBlocks and the same
59,568-byte list at `001B3000`. The observed color bases are
`001C3820` and `005C3820`, and the Z bases are `001D4020` and
`005D4020`. The normalized primer fingerprint is `EB54B588`.
The timed command, color and depth hashes, pixels, guards and ACKs
agree for corresponding depth clears.

Signed intervals below are Count from final SP, formed within each
matched sweep. Both halflines run with H_START closed.

| Halfline | Clear | Moved by 4 MiB | Terminal CURRENT difference | Raw MI.DP difference | Unread byte difference at the last cut |
| ---: | --- | --- | ---: | ---: | ---: |
| 192 | Far | Color | −578,611…−577,488 | −582,186…−581,076 | −7,184…−7,024 |
| 192 | Far | Z | −576,818…−575,694 | −580,393…−579,030 | −7,184…−7,024 |
| 192 | Far | Both | −2,865…−1,486 | −2,857…−1,238 | −160…0 |
| 192 | Near | Color | −218,159…−216,786 | −219,437…−218,326 | −7,312 |
| 192 | Near | Z | −216,624…−215,246 | −217,898…−216,531 | −7,152 |
| 192 | Near | Both | −2,607…−1,232 | −2,347…−1,236 | 0 |
| 416 | Far | Color | −578,612…−577,232 | −582,187…−581,079 | −7,024 |
| 416 | Far | Z | −576,821…−575,438 | −580,394…−579,030 | −7,024 |
| 416 | Far | Both | −2,865…−1,485 | −2,856…−1,492 | 0 |
| 416 | Near | Color | −218,419…−217,549 | −219,692…−218,835 | −7,312 |
| 416 | Near | Z | −216,371…−215,501 | −217,646…−216,788 | −7,312 |
| 416 | Near | Both | −2,355…−1,486 | −2,095…−1,492 | −240 |

The terminal CURRENT interaction `both + original - color - Z`
is +1,150,879…+1,153,378 Count for the far clear and
+430,495…+432,739 for the near clear across the separate beam
windows. At final SP, CURRENT agrees across placements. The two
single moves have 328–560 fewer unread bytes at +65,536 Count
and 3,696–3,936 fewer at +524,288. The last cursor cut keeps
RDP work outstanding. The address cross describes the
tested placement without prescribing a physical memory bank decode.

Both selected native stacks complete all 64 functional visits.
Every terminal placement interval spans zero and the last cut
has the same unread bytes across placements within each cohort.
They report the baseline depth and reciprocal placement timing
flags. The original DTP2 selector passes all 32 visits and two
warmups. In comparisons with the new original-placement arm,
all launch brackets intersect. Five terminal CURRENT and one raw
MI.DP comparison exclude zero, with extremes within 819 Count.

The DTP3 scope ROM is
`a9bda9e250086190d87f08a097d41f3e9c328d9befe0951a655f5efd213bd30a`.
The archive for scored ROM
`2bec3b8484388d46e937c670ebfd6e93ebf30aceb37f24ced80d019bd06eba97`
retains the raw captures, signed and absolute brackets and the
handoff revision
`d281792918a2c1ec4b0006b00127badb5709c268a197d9fa09fffd14debaf376`.
[Scope and decoder](../rdp.md#color-and-z-placement-in-the-long-post-sp-tail)


### Mixed-depth cadence with matched coverage

Two independent direct NTSC SummerCart64 boots of
`a641bd9e82f08f0dac599c9df095f08278ca8d13d9b8603feef283c55d69e5fe`
passed 16 DTP4 visits and two uniform warmups each on an Expansion Pak.
Every reciprocal quartet shares the prefix-END, SP release and final-SP
apertures, as well as each of its three intermediate sample brackets.
The original 64-visit DTP3 scope passed on a separate cold boot of the
same build.

Both cadences accepted 3,498 of 7,188 covered pixels with the first
polarity and 3,690 with the complementary polarity. Each mask uses
71 near and 71 far footprint rows. Eleven accepted pixels move between
the two texture halves. The packet retains the per-footprint counts
and the projected and actual color and Z hashes.

The terminal CURRENT differences are alternating minus contiguous in
signed CP0 Count. The interaction subtracts the original-placement
cadence difference from the +4 MiB color-placement cadence difference
within the same reciprocal visit.

| Accepted pixels | Original color | Color +4 MiB | Interaction |
| ---: | ---: | ---: | ---: |
| 3,498 | −7,983 to −6,863 | +21,451 to +22,068 | +28,319 to +30,049 |
| 3,690 | +1,230 to +2,098 | −17,971 to −17,104 | −20,067 to −18,336 |

The raw MI.DP interaction is +28,074 to +30,034 and −20,311 to −18,348
Count respectively. At the +1,048,576 Count cursor cut the unread-byte
interaction is +528 and −368. Both pinned engines pass the frame and
guard checks and return terminal cadence intervals spanning zero.

The scope ROM, original and new physical packets, exact native
comparisons and both integrated landing transcripts are in
`Accu64Validation/runs/2ce9e7c5e1577a7d548e2c750df46391d0b23f9aecc4c2acaba106f59f612629/`.
The handoff SHA-256 is
`c7cbc2e2fa4769a6c68839b8d9792e5886905f4a6b2505d1005104487002c279`.


### Reciprocal placement with mixed-depth cadence

Two cold direct SummerCart64 NTSC Expansion Pak boots of scope ROM
`add59c48a4235a69ce33967c72409b2b304b68b04907be6771aa6bbd6efbade1`
completed all 32 DTP5 visits and both warmups with zero flags.
The common halfline-192 apertures across both boots are 389–444 Count
for prefix END, 8,197–8,233 for release and 8,197–8,265 for final SP.
Each eight-arm visit also intersects at final SP's CURRENT sample and
all three delayed CURRENT cuts. Both cadences retained 3,498 or 3,690
accepted pixels out of the same 7,188 covered pixels, depending on polarity.
The packet retains the per-footprint counts, rendered hashes and guards.

These terminal CURRENT and raw MI.DP intervals subtract the original
placement's alternating-minus-contiguous cadence difference from the
cadence difference of each moved placement. All entries are signed CP0
Count with the endpoint brackets propagated.

| Accepted pixels | Endpoint | Color +4 MiB | Depth +4 MiB | Both +4 MiB |
| ---: | --- | ---: | ---: | ---: |
| 3,498 | Terminal CURRENT | +28,315 to +30,055 | +28,318 to +30,056 | −1,122 to +1,122 |
| 3,498 | Raw MI.DP | +28,332 to +30,549 | +28,334 to +30,294 | −1,108 to +1,114 |
| 3,690 | Terminal CURRENT | −20,068 to −18,591 | −20,323 to −18,335 | −1,375 to +614 |
| 3,690 | Raw MI.DP | −20,056 to −18,854 | −20,565 to −18,348 | −1,363 to +849 |

The cadence interaction has the same sign and similar magnitude for
either single move, and the both-moved case returns close to the
original. Absolute terminal CURRENT remains +1,483 to +2,867 Count
later for depth-only versus color-only, and −2,355 to −977 Count
earlier for both moved versus original. At the +1,048,576 Count cut,
depth-only leaves up to 240 more unread bytes than color-only. The
both-moved and original cursor values agree at every sampled cut.

The pinned ares and Mupen stacks each complete 32 visits with all
data and guard checks and all phase groups intact. Their single-move
cadence contrasts span zero for both endpoints. The raw packets,
scoped ROM and signed comparisons are archived under
`Accu64Validation/runs/9034fbf7aea5b5a3d65c576c38dd5bd0853a4b64eb33796080f98eff35aa4da1/`.
The locked reference inputs use SHA-256
`e33130f431bcfc82c88439e9e97afce46dd2ae843200f3cfd53e4a0f0c3d7440`.
The handoff SHA-256 is
`40e12d68aad42355306ad234096ca9e90a20c4bfc434a7b5151c83e5dfbcaf55`.
[Scope and decoder](../rdp.md#mixed-depth-rows-in-the-long-post-sp-tail)


## GPU color writes across the depth buffer

Two independent NTSC Expansion Pak cold boots used direct SummerCart64
and passed all 32 measured visits and both uniform warmups on
`924f7a8e22b74af0499457c8d94452c97335f3d0ebaf150fb4c81a42dad95e3f`.
The raw packets have SHA-256 values
`331d858fdb2e281f50d89cc7dd6ccdc466a92bf9806469d933ef69a3b00cc652`
and `44bc630f6cd430c15881a3c3215378cc9a7b2e01cc9dbad450e3c0fe826cbfdb`.

The second primer color fill covered addresses `001D5020…001DB01F`
inside Z or `001A5020…001AB01F` in disjoint scratch. It reached its own
FullSync in 5,805–5,840 Count for the alias and 5,787–5,871 for the
disjoint fill. The pre-list Z words at the boundaries of rows 8–55 were
`0/FFFCFFFC/FFFCFFFC/0` for the alias arm and zero throughout the
disjoint arm. Measured lists retained fingerprint `333EF487` and range
`001B3000…001C18B0` with 80 uploads. The alias rendered mixed color
and Z hashes `ECF5C60B/3303F01D`. The disjoint arm kept the near clear's
`3281DDC5/38699DC5`. All guards and SP/DP ACKs passed.

| Treatment and VI | Final SP → terminal CURRENT contrast, Count | Final SP → raw MI.DP contrast, Count |
| --- | ---: | ---: |
| Alias minus disjoint, H_START zero | +533,178…+534,828 | +533,196…+534,822 |
| Alias minus disjoint, VI disabled | +529,610…+531,022 | +529,615…+531,016 |
| Disjoint minus near, H_START zero | −590…+342 | −840…+586 |
| Disjoint minus near, VI disabled | −845…+828 | −839…+822 |

All 16 physical alias/disjoint pairs across the two boots had
intersecting beam-relative prefix-offer and SP-release brackets. The
alias had 1,128 more unread bytes at +65,536 Count, 9,072–9,312 at
+524,288 and 17,424–17,872 at +1,048,576. The unmodified far-minus-near
controls give the same byte contrasts at those cuts. Only the first two
draw footprints fall inside the overwritten depth rows, so the terminal
alias contrast is smaller than the whole-frame far-minus-near contrast
of +1,113,540…+1,122,650 Count. Raw MI.DP was clear on both sides of all
three physical cuts. Disjoint and near had identical cursors at the
three fixed cuts.

Under lock `1ac4f0d5048d37ed43a5e5d7a6079f05b55c4c3f8e7ad6873bde62728257510c`,
both pinned native replays passed the functional checks and all 32 visits.
Alias-minus-disjoint terminal CURRENT was −369…+335 Count in ares
and −295…+463 in Mupen64Plus. Their three fixed-cut contrasts were zero.
Ares still had raw MI.DP clear at those cuts, while Mupen64Plus had
already asserted it. The raw data keeps those conditions with the
signed results.

A separate cold run of the unparameterized test on this build passed
all 32 original timing rows and both warmups. Its raw packet SHA-256 is
`08df71ee9d1da55315173bf010417a964fb79b785a2ba413ba358b5aef3005a9`.
The validation archive keyed by integrated ROM SHA-256
`703e8da4a687709dd54449c45a538bd7366c158983ffcd353e896f291a3f23b4`
retains both scope ROMs, both original and new hardware controls, the
pinned native packets and the integrated logs.

[Fixture and decoder](../rdp.md#gpu-color-writes-across-the-depth-buffer)

## Fixed-cadence retained mapped DPC work

Standalone ROM
`d3634d68e2df495f5eb05b68315df82c9f352827bde487b8f97188efede663cd`
passed 96 measured arms and six warmups on three independent
cold NTSC N64 boots. All used direct SummerCart64 boot, an
Expansion Pak and libdragon `e356bf3f56f7`. The older paced
fetch and cursor visits variants retain their qualified loadable
ELF bytes. The new fixture reuses their original synthetic draws,
texture data and fixed 26-offer cadence.
[Fixture and decoder](../rdp.md#retained-mapped-work-with-a-fixed-mi-polling-schedule)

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
[Fixture and decoder](../rdp.md#retained-mapped-work-with-aa0-and-aa1)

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
[Fixture and decoder](../rdp.md#intermediate-current-with-aa0-and-aa1)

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
[Fixture and decoder](../rdp.md#repeated-texture-uploads-at-pre-end-cuts)

### Texture-source row history before a common suffix

Two independent direct SummerCart64 cold boots of scope ROM
`68ac5c7c43b41dc3c52b5104a3a9ddd59fff90f7ebba57346e61dca255c2ade9`
passed all 32 visits each on the original NTSC Expansion Pak console.
All 16 rotated/repeated pairs per boot had intersecting offer and
cut apertures. At the pre-suffix cut, visible scanout retained
17,216 unread bytes at beam 208 and stopped scanout retained
17,056. Each rotated-minus-repeated cursor contrast was zero.
Raw MI.DP was clear at every cut.

The envelopes below are in Count and contain signed comparisons
formed inside each matched reciprocal visit. The common suffix
columns start at the observed CURRENT crossing of the prefix
boundary. That crossing is a fetch witness. Draw retirement can
occur later, and the separate suffix-offer intervals retain the
queued prefix delay.

| Scanout and suffix | First END to terminal CURRENT | First END to raw MI.DP | Prefix cursor to terminal CURRENT | Prefix cursor to raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Off, 2 uploads | −397…+269 | −521…+393 | −407…+406 | −403…+403 |
| Off, 18 uploads | −397…+400 | −392…+392 | −408…+532 | −403…+529 |
| Visible, 2 uploads | −653…+782 | −521…+774 | −411…+667 | −276…+659 |
| Visible, 18 uploads | −1679…+1550 | −1674…+1674 | −1561…+1432 | −1556…+1556 |

No signed direction repeated across all visits of any profile.
Color and depth frame hashes and command witnesses matched within
each suffix length. The settled draws had color hash `3f4095f7`
and depth hashes `5d1273e5` and `c36a5be5` for the short and
long suffixes.

Pinned ares `d1a991e3` and Mupen `6e9df75f` under reference
lock `3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
passed all 32 functional visits. Their signed intervals included
zero at every timing comparison. At the visible cut ares was 160
bytes ahead of the physical cursor, and Mupen had fetched the
entire prefix. For the visible long suffix, absolute first-END
to terminal CURRENT was +1,524,479…+1,526,158 Count on N64
and +1,003,390…+1,003,534 on ares. The rotation comparison
shows a much smaller effect under this fixture's traffic.

The scope and integrated ROM, console packets, pinned native receipts
and individual brackets are in
`Accu64Validation/runs/4a74c59c7400185f04bb2d72f40a2e1408c3cc4a1c6fae308008d5b2b8dc9440/`.
[Fixture and decoder](../rdp.md#texture-source-row-history-before-a-common-suffix)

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

[Fixture and decoder](../rdp.md#triangle-2-depth-visibility-at-the-first-upload-cut).

### Retained 0F depth alignment and draw cadence

RZA1 (#2476 parameter 1) uses the four original depth footprints and
resident textures with H_START zero. Two independent NTSC SummerCart64
boots with an Expansion Pak and four neutral controllers passed all
352 visits each. All 352 START and END launch brackets intersect across
boots. Each boot supplies 936 phase-matched signed comparisons. The
color and Z hashes agree across alignment and placement, and the
guard and IRQ-acknowledgement checks pass.

Eight draws of each footprint give these signed effects for a joint
+8-byte shift of the color and Z base. The table spans the within-boot,
matched-phase reciprocal differences from both boots, in Count.

| Footprint | Shared terminal CURRENT | Shared raw MI.DP | Split terminal CURRENT | Split raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| A | −8,783…−8,626 | −11,656…−11,448 | −6,220…−6,064 | −8,200…−7,992 |
| B | +3,955…+4,173 | +5,367…+5,512 | +3,570…+3,789 | +4,790…+4,998 |
| C | +2,674…+2,894 | +3,639…+3,784 | +1,968…+2,192 | +2,615…+2,760 |
| D | −9,166…−8,947 | −12,040…−11,832 | −6,414…−6,195 | −8,521…−8,375 |

At the original alignment, the first CURRENT poll already sees terminal
in the one-draw arms, within 82 Count of the draw offer. The short
two-draw arms reach terminal at 130…211 Count. The independent MI.DP
visits still place IRQ 5,874…9,164 Count after terminal for one draw
and 11,569…18,058 for two. Across the eight- and sixteen-draw runs,
there is still 11,120…17,865 Count between terminal CURRENT and raw
MI.DP. The two witnesses bracket the service remaining after the
command cursor reaches END. Internal draw issue and FIFO occupancy
remain unresolved.

The following repeated-service estimates sum the phase-matched
sixteen-minus-eight raw MI.DP contrasts for the two shapes in each
pair and divide by eight. Values are in Count per pair, rounded outward.
The selected ares underprices A/B by about 1,000 Count on the shared
placement while overlapping C/D. Mupen completes the byte and IRQ
acknowledgement guards and gives just 95…129 Count per pair.

| Footprint pair | Shared N64 | Shared ares | Split N64 | Split ares |
| --- | ---: | ---: | ---: | ---: |
| A/B | 15,702…15,747 | 14,668…14,708 | 12,109…12,146 | 11,356…11,396 |
| C/D | 16,877…16,914 | 16,908…16,948 | 13,206…13,251 | 12,876…12,915 |

Both pinned native runs complete all 352 visits with matching data
guards. All launch brackets intersect each cold boot. The guest timing
grade fails on both, with 34/352 ares and 16/352 Mupen timing brackets
overlapping each boot. The exact component receipts and signed
native-minus-console comparisons are retained separately from the
physical bands.

An exploratory color-only +32 arm timed out without observing terminal
CURRENT by 800,000 Count on both cold scout boots. Its raw packets are
retained. The qualified matrix covers joint shifts, and the cause of
the single-surface result remains open. The earlier #1484 first-cut
schedule is preserved.

The compact four-visit Default row completed in 167.073 ms from the
USB RUN request to test end. The warm #1482–1484 holdouts and the
compact visits on either side passed. The integrated runtime ROM
`5bfd555a14c65496c51b73ad2c0e73c7e0ec5c3bbc25e2ba0afa4a0c4c351977`
passed 1,453 rows in cold Default and same-boot warm ALL, including
258 expected skips per batch. All 1,452 inherited outcomes match the
qualified main captures. The exact scoped ROM
`519ff0a845d203b4faf952104f179854b997fa489b2fdb66834d6f925ca64a6b`,
two raw console packets, preflight, native receipts and full landing
captures are retained under the scoped ROM hash in Accu64Validation.
[Fixture and decoder](../rdp.md#retained-0f-depth-alignment-and-draw-cadence)

### Retained 0F depth span boundaries

RZB1 (#2480 parameter 1) runs 352 visits with eight repeated straight
spans as its main comparison. Each geometry has separate terminal
CURRENT and raw MI.DP observations in both orders and both placements.
The color and depth checks verify every covered pixel, including the
last pixel of the one-pixel endpoint steps. The existing sloping
reference and the new aligned straight span use the same
1/2/8/16-draw series.

With the left edge at byte phase 0, moving the geometric right edge
from one pixel short to exactly on either boundary adds time while
the number of covered 64-bit words stays fixed. Moving one pixel
beyond it adds a covered word. The equal-width phase-32 span crosses
an additional 64-byte boundary relative to phase 0 and finishes
slightly earlier. The phase-8 span crosses an additional 32-byte
boundary relative to phase 32 and finishes later. These comparisons
constrain a model that prices crossings by geometric phase. They
leave the individual color and depth contributions unresolved.

The signed contrasts below use phase-matched visits from the two
qualified cold SummerCart64 boots. Each figure is in Count for the
eight-draw list.

| Equal-width contrast | Shared CURRENT | Shared MI.DP | Split CURRENT | Split MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Phase 32 minus phase 0 | −270…−49 | −393…−185 | −335…−112 | −327…−183 |
| Phase 8 minus phase 32 | +3,249…+3,469 | +4,408…+4,553 | +1,074…+1,296 | +1,335…+1,479 |

At phase 0 on the shared placement, moving to the exact 32-byte
edge adds +3,897…+4,167 Count to raw MI.DP. The exact 64-byte edge
adds +9,976…+10,122 relative to its own one-pixel-short control.
At phase 32, stepping the pitch to 520 bytes adds +3,320…+3,464
Count to shared raw MI.DP.

The original two-scout calibration rejected one scored full boot.
All functional checks and all 176 MI.DP timing intervals passed.
Twenty-five absolute CURRENT intervals missed. The largest miss
was on the 16-draw aligned shared arm, which reached END six
64-Count polls later. The START and END offer brackets intersect,
and the independent MI.DP visits for that arm stay within one poll.
The underlying CURRENT phase is unresolved. The four prequalification
packets define the CURRENT bands, with one poll of margin per endpoint.
The raw MI.DP bands and the three-visit Default grade retain the
original two-scout calibration. RZA1 retains its original grade and
the warm comparison reports signed CURRENT observations against
both of its original cold boots.

Both cold scored boots passed 352/352 visits on exact scope ROM
`06126ecfb0a343a55c2c791104fe849228027b8e3d51796aec15e809cf1f2ee7`.
All launch brackets intersect across boots. Three raw CURRENT brackets
were disjoint and all independent MI.DP brackets overlap. The warm
RZA1 full and compact checks passed between compact RZB1 visits.
The three-visit NTSC Expansion Pak Default check took 189.595 ms
from USB RUN to test end. The cold compact mailbox passed as well.

Pinned Mupen completed 352/352 visits and overlapped eight hardware
timing brackets on each boot. Pinned ares completed the three compact
visits after the full scout reached the packet driver's timeout. Both
native runs preserve the data guards. Their shared phase-8 minus
phase-32 raw MI.DP contrasts are −65…+65 and −76…+76 Count respectively.
The Accu64Validation archive under the scoped ROM hash contains the
exact request, original and revised calibration data, launch brackets,
component receipts, and signed comparisons.

[Fixture and decoder](../rdp.md#retained-0f-depth-span-boundaries)

## Visible graphics yield with mapped work unread

ID 1158 matched on two independent cold SummerCart64 direct NTSC
boots and a targeted USB rerun after each boot. Each sweep ran nine
trials in reciprocal order using an Expansion Pak, four neutral
controller ports and libdragon `e356bf3f56f7`. The scoped FAST ROM
SHA-256 was
`67390a2b30442064e4198a482d8ddb46bb9e92b66ec2b38ea56b32ee905affe5`.
The scoped skip list limits unrelated telemetry. All 36 trials
matched their IRQ, cursor and surface controls.
[Fixture](../rdp.md#mapped-backlog-across-visible-graphics-yield-and-resume)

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

### CMD_BUSY and raw MI.DP on adjacent reads

Two independent direct NTSC SummerCart64 cold boots of the VYR1 profile
completed all 24 visits each with the existing Expansion Pak and visible
halfline-192 setup. For both boots, the first MI.DP-positive triplet read
CMD_BUSY clear on both sides of MI. The second STATUS was always
`0x80`. On seven visits the first STATUS was `0xA8`, and on one it
was `0x88`. The remaining 40 first samples read `0x80`.
The physical Count apertures were 12–15 for STATUS reads and 7–8 for MI.

Two visits on the first boot and six on the second placed CMD_BUSY
clear strictly before raw MI.DP. Those eight signed intervals had
lower bounds from −115 to −111 Count and upper bounds from −26 to −25.
The remaining 40 intervals overlapped zero. No visit sampled CMD_BUSY
set after a positive MI read.

| Arm | Hardware raw MI.DP from audio release, Count | Sealed ares, Count |
| --- | ---: | ---: |
| Live yield | +289,157 to +290,252 | +280,116 to +280,340 |
| No yield | +288,946 to +289,768 | +280,098 to +280,275 |
| Drained | −1,181 to −634 | −1,275 to −652 |

The ares executable `49f92c908b74e41c213473f68848640c89412781d16e85ea22388cbbf36a91a1`
completed all 24 VYR1 visits and returned `0x80` on both sides of its
first positive MI read in every visit. Its signed edge brackets all
overlapped zero. On the original Default ROM, a separate passive trace
placed raw MI.DP two master clocks after the earlier STATUS read and
42 master clocks before the MI read. VYR1 retains that earlier trace
and the several-thousand-Count live raw IRQ difference as separate evidence.

The legacy snapshot, drain loop, trial and setup functions are
byte-identical at the same linked addresses as the baseline.
Their STATUS and MI load PCs remain `0x800813F0` and `0x800813F8`.
VYR1's timed STATUS/MI/STATUS loads run at
`0x801FC2A4`, `0x801FC2B0` and `0x801FC2BC`.

The scoped ROM SHA-256 is
`9109c87d1e05422ec64fd818baf6c79dc67b65e33261e667a15154d3213ea581`.
The [fixture and decoder](../rdp.md#mapped-backlog-across-visible-graphics-yield-and-resume)
document the selection and packet.
The raw console and native packets, signed bounds, wire captures and
layout check are retained under
`Accu64Validation/runs/b03142193fb6e9c4ab67d27e8a40756c8f1384ee611cc90e209ee641a4d97e42/`.
The same candidate passed all 1,090 Default and warm ALL rows with
no unexpected skips. Both batches also passed the independent #1157
fetch timing, #1158 first Default visit and #1163 ownership checks.

## Graphics startup after serial DMEM and IMEM DMA

Two independent cold NTSC N64 boots with an Expansion Pak and
EverDrive-64 X7 used standalone ROM `c9361abe5c4a0f88ea7c160897a69a1029720a7679f64561a6fd5a608b6883f3`.
Both boots passed all 12 trials for payload, guard, release-phase,
END/CURRENT, terminal cursors and interrupt order. Each release
used the transition to VI_CURRENT 118 with scanout closed.
[Fixture and decoder](../rdp.md#graphics-startup-after-serial-dmem-and-imem-dma)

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

### Short transfers after the empty startup END

Scope ROM
`c9148cf775fb8a7cb2253384d5b6288e58719a36f3e2b747052219d8ac0969bf`
completed all 16 visits on each of two independent cold,
direct SummerCart64 NTSC boots with an Expansion Pak.
The original serial bootstrap and producer images and
the original work buffer addresses match the base ROM.
DSS1 keeps the long reads in both arms and changes only the
two short RD_LEN issue instructions in the copied suffix.
The first qword changed from `00000000 1C8846B3` to
`E7000000 00000000` in every arm. Payloads, guards, terminal
cursors and individual SP and DP ACKs passed on both boots.
The original #1434 selector also passed all 12 arms on its
own cold direct boot.

| From HALT release, Count | Short incoming reads | Sham |
| --- | ---: | ---: |
| Empty END | 1,299–1,332 | 1,299–1,332 |
| END +8 | 1,813–1,846 | 1,735–1,768 |
| CURRENT +8 | 1,814–1,864 | 1,736–1,768 |

All corresponding release brackets overlap across the two
boots and both native stacks. Within each phase-matched
console visit pair, the signed DMA-minus-sham contrast
was +45…+111 Count at END +8 and +46…+128 at CURRENT +8.
Measured from the empty END to END +8, the signed contrast
was +17…+139 Count. The active IMEM issue and idle markers
were +1,687…+1,721 and +1,730…+1,769 from release. The DMEM
slot and idle markers were +1,730…+1,769 and +1,797…+1,835.
These marker brackets can overlap. The paced word read has
its own measured aperture and observer workload.

Selected ares completed all 16 visits. Its active END +8
bracket was +1,675…+1,709 Count, with an empty-END-to-+8
contrast of +11…+133. Selected Mupen64Plus finished all
16 visits. In all four END-only visits its first post-release
sample was terminal END, leaving both intermediate ENDs
unobserved and tripping the END witness guard. Payload
and terminal checks passed. These are synthetic timings
at halfline 118 with VI stopped after alignment.

The archive for regular ROM
`3bf55ee98f387e6dfc41baaaf34d7a8e8674fb67ef67ab47f4698f4f116e84bb`
retains the exact images, both physical captures, raw
independent observations, and the paired signed analysis
under reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
[Scope and decoder](../rdp.md#short-transfers-after-the-empty-startup-end)

### CPU publication around an RSP refill

The DLR1 ROM
`0e0130b026442110e3f4e1ac2b9ddd8a4b0483b2f622f94f6be6645f36ca44b4`
selects `RUN 1434 00000004`. Two independent direct SummerCart64
cold boots on the original NTSC N64 with an Expansion Pak passed
all 80 visits per boot. All 40 short-IMEM and NOP pairs per boot
intersect at the measured release aperture. The input source is
physical `0x268800`, with tags at `0x268870` and `0x268880`.
The fixed CACHE PCs are `0x80268148` and `0x80268154`, and
the RSP issues the 320-byte RD_LEN at local PC `0x114`.

In both reciprocal visits on both boots, the +2,208 Count gate
gives intersecting realized CACHE brackets. The shared first
CACHE brackets lie within +2,226…+2,233 Count from release.
The second brackets lie within +2,232…+2,239. The NOP arm
receives both old lines and the short-IMEM arm receives both new
lines. The early +850 gate receives both new lines. The +3,300 gate
and the separate post-BREAK writeback control receive both old
lines. Every tagged read in these two boots returns either all
old or all replacement words. Five quiet/polled pairs per boot
intersect for the first CACHE and agree on the received words.

| Post-BREAK publication controls | RD_LEN from release | Public BUSY clear from release |
| --- | ---: | ---: |
| N64, NOP prefix | 2,177…2,215 | 2,230…2,266 |
| N64, 136-byte IMEM prefix | 2,205…2,273 | 2,257…2,301 |
| ares, NOP prefix | 2,057…2,091 | 2,106…2,141 |
| ares, 136-byte IMEM prefix | 2,035…2,070 | 2,085…2,119 |

The table gives CP0 Count intervals. The matched N64 +2,208
gate's signed short-minus-NOP RD_LEN intervals span −9…+98 Count
and the public BUSY-clear contrasts span −24…+102. The Count
apertures overlap zero even though the returned versions differ.
The guest scores the early, late and post-BREAK tags and the
pilot-calibrated wait-visit RD_LEN and BREAK windows. The decoder
retains signed contrasts at each paired realized phase.

With the exact pinned ares stack, all 80 visits complete and
the functional checks pass. Both prefixes miss the wait
timing bands and return both old lines at the +2,208 gate.
On the pinned Mupen stack, both issue signals and BREAK are
already visible at the first CPU status sample. All 80 visits
complete, and the timing, marker and early-data checks flag
the mismatch. The exact engine and component identities are
in the receipts for reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.

| Packet | SHA-256 |
| --- | --- |
| SC64 A | `3ba6eecbc72ab5d44a2745642ab70002c6ebbe6462b1d3bdf407dfef21f91b71` |
| SC64 B | `cac661fdf217264f55f6a099d56f47293f4d812bbdd56425160e6f8f651301bd` |
| ares | `bdf3a36b1e4b35087bf43363f9c13db470fe7b4a20056c85b0e0abd2ef7fcbdd` |
| Mupen | `a5d8265d5f190edf0d5e9cb16de44f79a140db398ca44cbb44823ea08959da88` |

The same-build DSS3 selector passed its 64 visits and all 16
release quartets on a separate direct cold boot. Its raw packet is
`68f35557eb59d15a03886e6789ef8055c60ac6c93f08debf7b56e54f43ad8782`.

The archive is indexed by integrated ROM SHA-256
`5f7add8d302e4cb71f47b2fb01626f5725cc21e69ede31ff7cfdbeb82024c31e`.
It retains the handoff revision
`6c88bb876ad5b82c87a258e9b09f51544bcf352d6d7cc903661d5727fdfdbd0d`.
[Scope and decoder](../rdp.md#cpu-publication-around-an-rsp-refill)

### Adjacent hit writebacks around the 128-byte offset

Two independent direct SummerCart64 cold boots on an NTSC N64 with
Expansion Pak passed all 96 DLR2 visits per boot. The exact scoped ROM
is `d624ebd304c322fcfabb0114d7667a0a8f02419a2531e1db6ba9d2d9a0ea0fdd`.
Both use the DLR1 CPU writeback PCs, RSP offer PC, source at `268800`
and stopped-VI launch. The two tested adjacent pairs are
`268860/268870` and `268870/268880`.

At +2,208 and +2,216 with the 136-byte IMEM prefix, all eight
same-gate placement pairs with the two CACHE brackets and release
matched (four per boot) read new/old at `60/70` and new/new at
`70/80`. The common CACHE apertures lie within +2,224…+2,233
and +2,230…+2,239 Count from release. The same payload distinction
also appears at +2,208 with deferred status observation on both
boots. Each boot has six mixed payloads, all new/old at `60/70`.
Every other arm still checked all copied words, backing, DMEM
neighbors, final cursors and ACK.

For the eight matching polled pairs, the signed inside-minus-boundary
RD_LEN intervals span −68…+69 Count and completion intervals span
−53…+53. The timing brackets overlap even when the data versions differ.
Nine quiet-versus-polled comparisons per boot intersect both CACHE
brackets and the release aperture. The payload differs in three on the
first boot and one on the second.

The decoder explicitly scores old/old for the NOP prefix and new/new
for the short-IMEM prefix at +2,208 if the measured aperture intersects
the common calibration from both original DLR1 boots. All four
original comparisons pass. Each DLR2 boot has one eligible comparison
and one with an earlier NOP writeback aperture. Both eligible comparisons
pass. Polled and quiet observations remain in the raw capture.

The pinned native ares and Mupen both complete all 96 visits and
return no mixed payloads. Ares passes the guest controls and has
no visit in the calibrated crossover aperture. Mupen misses
the event and payload guards. The archive named by integrated ROM
SHA-256 `f08bc522635724688b8fb0a316ef1e3af3755c1f65179c23968e326c71cac9b4`
retains both exact native comparisons and the hardware observations.

### One CPU writeback during the late RSP refill

Two direct SummerCart64 cold boots of DLR3 passed all 72 visits
each on the original NTSC N64 with Expansion Pak. The scoped ROM
SHA-256 is `99e6a204cf75a9380fec109036feb66eefbec6b7ad09a59e27845a2b0c2411ff`.
All 72 same-key release and CACHE pairs intersect across boots and
agree on every selected payload word. The source, DMEM destination,
RSP program, and CPU release, CACHE and STATUS PCs match DLR2.

| Deferred STATUS gate | Source +60 | Source +70 | Source +80 |
| ---: | :---: | :---: | :---: |
| +2,216 | new | new | new |
| +2,224 | old | old | new |
| +2,232 | old | old | old |

Each result applies to all four words of the targeted line in both
reciprocal visits on both boots. The untouched words stayed old. All
36 same-gate deferred comparisons of `60` versus `70` intersected and
agreed. At +2,224 all eight interior-versus-boundary comparisons intersected
and differed. Their common dirty CACHE brackets are within +2,232…+2,240
Count from release, with the clean CACHE hit within +2,239…+2,244.
The ordered read falls within +2,244…+2,288 and returns the new CPU
backing word. This separates the two sides of the 128-byte boundary
at the sampled resolution. The two interior transitions fall in the
same sampled interval.

At the nominal +2,224 gate, the polled visits issue their dirty CACHE
operation at +2,253…+2,262 and read old at all three offsets. All 26
within-boot quiet-versus-polled comparisons per boot with matching
release and both CACHE apertures agree on the payload. The +2,208
polled visits separately bracket the RSP's RD_LEN offer within
+2,205…+2,295 and completion within +2,279…+2,323 from release.
Later polled visits can coalesce the offer and idle signals, and the
packet retains their wider brackets.

Pinned ares completes all 72 visits and passes the guest guards. It
matches four polled release and CACHE apertures per boot and sees the
wrong version in two. Pinned Mupen also completes 72, returns old in
all of them, reports flags `0x18` and has no match on both CACHE
brackets. Neither supplies a phase-matched deferred crossover.
The locked native builds and raw comparisons are in the archive
named by integrated ROM SHA-256
`b23650ca9111642cde7cb83a607aea70fbe53d33424263bbbee55e59a27f3b16`.

The same-build DLR2 control passes all 96 visits and its eligible
prefix crossover. It preserves four mixed visits. Against the two
archived DLR2 boots, 89/92 and 90/93 aperture-matched rows preserve the
sampled versions. The archive retains this independent variation.

### Serial startup DMA after a late horizontal close

The DSS3 profile (`RUN 1434 00000003`) completed 64/64 visits
on each of two direct SummerCart64 cold boots with an NTSC N64
and Expansion Pak. All 16 within-boot release quartets and
all 64 corresponding cross-boot release apertures intersect.
The bootstrap, RSP producer, installed CPU release and read
instructions, and fixed memory addresses match the DSS2 ELF.

Across the two boots, the signed late-close minus settled-closed
contrast is +10 to +164 Count for long DMEM offer to idle,
+33 to +218 for long IMEM offer to idle, and +151 to +234
from release to empty END. The visible minus settled-closed
contrast is +56 to +219 for IMEM and +150 to +239 to empty END.
Every matched late-close versus visible pair overlaps zero for
those two scored intervals. The pixel-type reset brings both
back into overlap with settled closed. On hardware that reset
also restarts VI_CURRENT. Raw packets keep the time from restore
to release and the fresh halfline-118 aperture.

The pinned ares and Mupen stacks under reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
each complete 64 visits and check all payloads. Ares sees
overlapping timing in all four VI states and reports contrast
flag `0x200`. Mupen reports `0x80` from the missing independent
SP and END milestones. Its CURRENT and outgoing-word controls
pass. The unchanged DSS2 selector passed all 48 visits from
the same scored build on a separate cold boot.

The validation archive is keyed by scored ROM SHA-256
`548ab1b5f87468bea7533906282b10bcc58fa7676e9a7840d33f584e984b5dcd`.
The scoped cartridge SHA-256 is
`8b6a53d880460e04eb419bf548f36115c516dc38e264988e02ae11981068968a`.
The archive includes the exact request revision
`5eb5344bca6e7170aee3c2c0823eb1a68fec7a78e7dcb943466408f709534c51`,
physical and emulator packets, the same-build DSS2 holdout,
and the complete signed comparisons.

[Fixture details](../rdp.md#serial-startup-dma-after-a-late-horizontal-close)

### Serial startup DMA under three VI states

Two independent cold direct SummerCart64 NTSC boots with an
Expansion Pak passed all 48 DSS2 visits. All corresponding
release apertures intersect across the three VI states and
both boots. The original DSS1 sampler, bootstrap and RSP
producer bytes and work addresses match the earlier layout.
The DSS1 selector passed all 16 holdout visits on a separate cold boot.
Both incoming short-transfer variants retain their original
payload, cursor and interrupt checks. The integrated ROM
passed the 1,086-row cold Default and warm ALL batches with
zero changed verdicts or unexpected skips.

The table gives signed CP0 Count differences pooled over the
matched visits. Each long duration starts at its own observed
offer and ends at its own first idle marker.

| Marker or interval | Closed minus stopped | Visible minus closed |
| --- | ---: | ---: |
| First long DMEM offer | −37…+38 | −54…+39 |
| Long DMEM offer to idle | −66…+66 | −8…+130 |
| Long DMEM idle | −33…+33 | +6…+98 |
| Long IMEM offer to idle | −64…+63 | +74…+220 |
| Empty END | −33…+33 | +175…+253 |
| END +8 | −33…+33 | +161…+262 |

The long DMEM idle marker arrives later with visible scanout,
while the independent DMEM duration contrast includes zero.
The long IMEM duration is longer in every matched visible
comparison. The visible-minus-closed empty-END to END +8
contrast spans −76…+84 Count.

The outgoing word's last-old to first-new bracket spans 51–66
Count with the delayed tighter observer, compared with 102–107
in the prior DSS1 cold A packet. All 24 paired word and END +8
brackets overlap after aligning release. Their signed difference
spans −48…+83 Count, leaving the hardware order unresolved.

Pinned ares passed all 48 visits and reported a visible-minus-
closed long IMEM duration of −58…+58 Count. Pinned Mupen
completed all visits and missed the exact intermediate ENDs
in its 12 END-only visits. Both retain the final data guards.
The native receipts bind reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.

The scoped ROM is
`3ddbdcbc665b7edd0188d109f7cf3ce6db29ece12921e57e35987d898052be7f`.
The archive for scored ROM
`e0180794a339eb04a75a0fe93119284d9e7353eb73d148d98d37128205749c1e`
retains the failed first cold attempt, both exact cold packets
and all independent observer brackets.
[Scope and decoder](../rdp.md#serial-startup-dma-under-three-vi-states)

## CPU work at paced END deadlines

ID 1153 matched all 40 trials across two independent cold NTSC
N64 boots and two same-boot USB reruns. The exact scored ROM
SHA-256 is `8c0c36c49889168665d02591ec6b2a61c8d9c2f2d4da0e1e21bb179fa78bc5c5`.
The console used libdragon `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. Every run covered
all five arms in forward and reverse order. The full color and
depth hashes `438D4965/16F0EEC5`, interior words, guards, terminal
cursor and DP acknowledgement passed throughout.
[Fixture](../rdp.md#cpu-work-at-paced-end-deadlines)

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

## Graphics renderer tail timing

ID 1151 matched all 24 trials across two independent cold NTSC N64
boots and their targeted USB reruns, using ROM
`bb4044c4f8f2e65446d6b735d1330c48c5113193ddfaf50487065e1032097642`.
The console used the pinned libdragon SDK `e356bf3f56f7`, Expansion Pak,
EverDrive-64 X7 and four neutral controllers. The original #1145
ownership records passed on both boots and targeted reruns. USB
verification also checked that running either ID retained the
other ID's trace.
[Fixture](../rdp.md#signed-renderer-tail)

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

## Graphics RSP startup and short END offers

ID 1146 matched on two independent cold NTSC N64 boots and
both targeted USB reruns. The scored ROM was
`b8574070f0de9bc2825edfeecd862e80f24b51716c8a6cc7bfe3539be4e1c67b`, using
libdragon `e356bf3f56f7`, an Expansion Pak, EverDrive-64 X7 and
four neutral controllers. Each sweep ran three reciprocal pairs.
All 24 trials completed with the same checksum, both guards,
the expected DMEM window and both acknowledged interrupts.
[Fixture](../rdp.md#graphics-rsp-startup-and-short-end-offers)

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
[Fixture](../rdp.md#graphics-rsp-yields-with-a-live-list-wrap)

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
[Test setup and scoring](../rdp.md#graphics-rsp-yield-and-rdp-drain)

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

## Title-style work around graphics receive

The extended #380 was built from `5381fb8` using the pinned SDK.
ROM SHA-256 `4a36a652123b1267595c78b4a3b1a036e23868c1e69d6226ee0810952e51c8a1`.
Two NTSC N64 cold boots with Expansion Pak, EverDrive-64 X7 and four
neutral controllers passed the 612-row startup batch and targeted
`RUN 380`. All 6 corrected optical packets matched their USB
reports. ID 139 retained the usual X7 boot difference. The established
paced scanout and DMA buffer addresses were retained.
[Title-style schedule](../rdp.md#title-style-work-around-graphics-receive)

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
[Fixture and decoder](../rdp.md#cpu-and-graphics-deadlines-at-a-one-slot-vi-mailbox)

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
[Fixture and decoder](../rdp.md#raw-dp-and-graphics-publication-at-the-vi-mailbox-deadline)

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
[Fixture and decoder](../rdp.md#active-dpc-at-the-vi-mailbox-deadline)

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

[Fixture and decoder](../rdp.md#accepted-graphics-backlog-versus-an-unissued-end-at-the-second-vi)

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
[Standalone schedule](../rdp.md#one-entry-vi-queue-across-graphics-receive)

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
[Standalone schedule](../rdp.md#cpu-sp-register-sampling-during-graphics-work)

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
[Standalone workload](../rdp.md#graphics-rsp-producer-clock-and-output-wait)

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
[Schedule and acceptance windows](../rdp.md#graphics-rsp-yield-and-rdp-drain)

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
receipt are separately timestamped. [Test schedule](../rdp.md#one-entry-vi-queue-during-graphics-wait)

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
[Test schedule and acceptance windows](../rdp.md#second-retrace-deadline-with-a-graphics-handoff)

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

## Single-row wide IMEM progress

The WIM1 scope of #1434 completed 32 visits on each of two independent
cold direct SummerCart64 NTSC boots with an Expansion Pak, four neutral
ports and libdragon `e356bf3f56f7`. The selected ROM hash is
`4a41078fd00fa11f4ca3f61c31dfc1f3668d66def8d682f20f9865c17b9474cd`.
The hardware packets have SHA-256
`72a25555084a90a43fa31a096ce3a793f420c32341167fc59c3a741379766aa3`
and `d7ebbd08c3fca6a782f61becef0b961117d8d3c0c78d63cfaf48e429154f8704`.

| Source page offset | Offer | First cursor advance | Final cursor | SP_STATUS BUSY clear | RSP post-drain Cause.IP2 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 330 | 83–158 | 85–160 | 751–850 | 817–896 | 586–599 |
| 380 | 83–158 | 85–160 | 760–858 | 758–856 | 583–594 |

All spans above are relative to the HALT-clear store in CP0 Count.
The cursor-only observer measures first-to-final advance at
592–773 Count across both source placements. The aligned-minus-330
Cause.IP2 intervals span −16 to +8 Count at matching launch apertures.
Cause.IP2 observes the resident issuer after it reads zero BUSY.
The SP_STATUS BUSY-clear and cursor timings come from their own visits.
Across launch-matched visits, SP_STATUS retirement was 220–308 Count
later than the Cause-only marker at offset 330 and 164–273 later at 380.
Register-observer visits recorded 87–90 iterations in the resident
BUSY loop, while the no-early-read and Cause-only controls recorded
22–30. The loop count attests resident execution across the interval
and remains separate from elapsed time and payload validity.

The ares device objects pinned by
`4e7fe75976a0f69949f66e684d8f0b429db5fcf9532b65fbb2d02de06d953734`
overlap all 16 phase-matched offer brackets and all 16 first-cursor
brackets. First-to-final cursor time is 147–465 Count short.
The Cause-only marker arrives 78–104 Count early. Selected Mupen
completes the payload and resident-code checks on every visit,
with no sampled BUSY or intermediate cursor. Its Cause-only marker
is 520–602 Count early. These comparisons use the authored quiet
single-row transfer and distinguish its initial and sustained service.

The original #1434 bootstrap and producer retain their linked addresses
and bytes. WIM1's issuer occupies 108 bytes below the incoming row.
The ROM, ELF, raw packets, original tutorial receipts and signed
comparisons are under
`Accu64Validation/runs/6aa6331f470b85b59a26ddf10801ad1cdd2fc715c1507d2c701240dba3fde937`.
[Fixture and decoder](../rdp.md#single-row-wide-imem-progress)

## Wide IMEM register-only observer

Two independent cold direct SummerCart64 NTSC boots passed all 56 WIO1
visits each. The cold mailbox ROM is
`dffeb95b2cfac37081ed27399cd4524e3d59d3e3c569b2e13585490783643fa3`.
The raw hardware packets are
`dbca77e64d8acd013cf3f9ed1ffde7684810fc01906a1f9e80b2be28d3de30eb`
and `7fbf42e14aad812cea853089bb66ca94216010fce9ac3b98391b7d174095eb12`.

| CPU observation | Release to Cause.IP2 | Release to observed BUSY clear | Resident iterations |
| --- | ---: | ---: | ---: |
| Quiet Cause-only | 583–601 | | 22–23 |
| Count at 40 / 80 Count | 584–596 / 583–595 | | 22–23 |
| DPC_STATUS at 40 / 80 Count | 558–600 / 560–601 | | 22–23 |
| SP_STATUS at 40 / 80 Count | 558–602 / 558–602 | 525–618 / 487–664 | 22–23 |

The spans are unions of release-relative Count brackets across source
phases and boots. All 32 within-boot SP_STATUS-minus-Count IRQ intervals
and all 32 SP_STATUS-minus-DPC_STATUS intervals contain zero. The former
span −37 to +19 Count, and the latter −43 to +44. Both cadences delivered
every scheduled tap, with a maximum opening delay of 12 Count. The Cause
bracket is wider when an MMIO load falls inside it. The BUSY-clear and
Cause endpoints remain separate.

WIM1's original storing observers yield 87–90 iterations on the two
archived console boots. A same-build repeat passed all 32 WIM1 visits and
recorded 85–88 iterations for its SP_STATUS observer. Across the 16
launch-matched comparisons at each WIO1 cadence, the WIM1 BUSY-clear
bracket is +173…+365 Count later at 40 Count and +151…+402 at 80 Count.
The WIM1 packet SHA-256 is
`e408cfc68d4528149818fd74cff6a3c0e38976ff6ca6d06d1a90f26761e4e7a5`.
The two samplers differ in sample schedule and work between reads.
The specific source of the original delay remains open.

| Exact native replay | Quiet IRQ minus hardware | 40-Count SP_STATUS IRQ minus hardware | 80-Count SP_STATUS IRQ minus hardware |
| --- | ---: | ---: | ---: |
| Selected ares 4f2ed700 | −108…−78 | −119…−40 | −119…−39 |
| Sealed ares f99e10e | −6…+24 | +198…+278 | +85…+140 |
| Selected Mupen64Plus | −602…−576 | −604…−552 | −603…−552 |

All 56 native launch brackets intersect the corresponding brackets on
both hardware boots. Selected ares records 84 resident iterations in
every arm. The sealed ares build records 24 in the quiet, Count and DPC
arms and 75 / 45 in the 40 / 80 SP_STATUS arms. Mupen records one resident
iteration and no sampled BUSY. All native replays preserve the terminal
cursors, copied bytes, resident code, guards and IRQ ACK. The guest grades
those witnesses, the sampler and the observed BUSY progression. Timing
intervals remain available independently in the decoder and archive.

The reference lock is
`4e7fe75976a0f69949f66e684d8f0b429db5fcf9532b65fbb2d02de06d953734`.
The sealed ares manifest has SHA-256
`d33e64099af3026a91b8e347e1a4a3c74e67ad486728f70f92b86ec9dbecadbb`.
The ROMs, ELF, wire frames, packets, pinned native receipts and signed
comparisons are in
`Accu64Validation/runs/aaf23df00088e0af56b04963bde458ceaf9aa4ce6b7581dd8dfbe8f3c649be21`.
[Fixture and decoder](../rdp.md#wide-imem-register-only-observer)

## Wide IMEM with cached CPU data accesses

Two independent cold direct SummerCart64 NTSC boots passed all 88 WIC1
visits each. The configured ROM SHA-256 is
`5dc54eada6ad93f5eec16598a90595b3956ce0fe5d845223039d4036d9aadb66`.
The raw hardware packets are
`f333dc31a06edaacf71485f8b4207d36dc47ce722aeb8113260ce381a9e4be25`
and `3cc106bc2c57c0c88c03224e17e75452ee05ae1c24071a9bb0f0fe4a854e1208`.

| CPU sampling arm | 64-Count cadence IRQ | 96-Count cadence IRQ | Resident RSP loops, 64 / 96 |
| --- | ---: | ---: | ---: |
| Register-only, hot hit, or hot hit plus cached store | 577–601 | 577–601 | 22 / 22 |
| Clean victim | 704–750 | 672–718 | 57 / 44 |
| Dirty victim | 895–948 | 769–815 | 105 / 68 |

The separate quiet Cause-only control measures 583–595 Count and 22
iterations. All IRQ intervals start at HALT clear and end at the
post-drain Cause.IP2 observation. The packet also retains Cause after
the CPU replay, raw MI.SP and ACK, the actual CPU read brackets and
the RSP payload and terminal cursor.

At intersecting release brackets, clean-minus-hot IRQ timing is
+103…+173 Count at the 64-Count cadence and +71…+141 at 96 Count.
Dirty-minus-clean is +145…+243 and +53…+142, respectively. Each
matched hot-store-minus-hot interval contains zero. Both cold-demand
primes take 21 Count to return their first timed load, compared with
one Count for the hot load. The dirty arms publish 19 and 13
displaced words, respectively. The hot logging words become visible
in the separate post-aperture writeback check. All cache tags, payloads
and backing neighbors pass.

All five native replays complete 88 functional visits. All launch
brackets intersect their console counterparts on both boots. Ares
`e843fcc` and the rebuilt Mupen fetch-only control leave clean
and dirty delays close to the quiet result. Ares `4c19efd`
overlaps all 16 hardware clean IRQ brackets at each cadence.
The rebuilt Mupen 3-master-clock fetch and 15-Count refill trial
overlaps all 16 fast clean brackets and two of the 16 slow clean
brackets. Both refill trials give the same timing for clean and
dirty victims within their own runs, with these signed IRQ errors
against the hardware dirty arms.

| Native minus hardware | 64-Count dirty | 96-Count dirty |
| --- | ---: | ---: |
| Ares 4c19efd | −203…−138 | −145…−56 |
| Rebuilt Mupen fetch and refill trial | −242…−144 | −168…−96 |

The native results use reference lock
`4e7fe75976a0f69949f66e684d8f0b429db5fcf9532b65fbb2d02de06d953734`.
The Mupen trial preserves the pinned RSP plugin and uses the current
research runner's rebuilt CPU core. Its full component identities
and those of the sealed ares runs are in the archive.

The ROMs, ELF, USB wire frames, stage receipts and signed comparisons
are in
`Accu64Validation/runs/5df894816f7fde685f139819eeb59d7a782a3c1fccd15e2be9df55fa539b59f3`.
[Fixture and decoder](../rdp.md#wide-imem-with-cached-cpu-data-accesses)

## Wide IMEM with cached write allocation

Two independent cold direct SummerCart64 NTSC boots passed all 136 WIC2
visits each. The configured ROM SHA-256 is
`c829d6dfa829b080fda7192d2ece6e1f1c52c9d87ed297d0c3a7b3354e610ae8`.
The raw hardware packets are
`81c12e126759fd38c045f84fb7a610acefb3119d85a3545e82f5a41d81f6c87e`
and `c9e5fa52ec060824962c4ba7e54f7d048dcc6c996ea21255d6b6116af9f41fcf`.

| Cadence | SW clean-minus-hit IRQ | SW dirty-minus-clean IRQ | SW clean first / max / last | SW dirty first / max / last |
| --- | ---: | ---: | ---: | ---: |
| 64 Count | +101…+177 | +142…+252 | 23 / 40–42 / 19–20 | 23 / 41–42 / 25 |
| 96 Count | +71…+144 | +51…+144 | 23 / 41 / 20 | 23 / 41–42 / 25 |

The installed demand instruction is at `802721F4` and the data
base is physical `275440`. Both WIC2 boots reproduce the resident work
counts of all 88 WIC1 controls on both archived boots. Each corresponding
phase-matched IRQ bracket intersects.

All 96 same-residency SW-minus-LW IRQ comparisons intersect zero.
The four-arm dirty-penalty difference
`(SW dirty − SW clean) − (LW dirty − LW clean)` is −99…+107 Count
at the 64-Count cadence and −91…+91 at 96. Every four-arm bracket
intersects zero. The clean SW and LW arms have identical RSP loop
counts. The dirty arms differ by at most one iteration.

The matched first allocating LW brackets are 21 Count and the
hot LW and SW brackets are one Count. The allocating SW brackets
measure the Count samples around the instruction. Post-aperture
checks independently observe the newly cached word, old backing
and the result of explicit writeback. The store arms publish 19
demand words at the 64-Count cadence and 13 at 96. The dirty-victim
arms separately publish the same number of displaced words.

Sealed ares `0ed5592` overlaps all 64 clean and dirty store IRQ
brackets across the two hardware boots. The previous `4c19efd`
overlaps all 32 clean store brackets and is 134–204 Count early
on the fast dirty brackets and 53–148 early on the slow ones.
Both complete all 136 functional visits. With `0ed5592`, the
maximum store-access bracket is 21 Count clean and 26 dirty,
compared with 40–42 and 41–42 on hardware. The DMA IRQ and CPU
access comparisons remain independent.

The `0ed5592` manifest SHA-256 is
`ba5922f780cc0d479c2b1b2e90086906fd3d488ce247ed499f65f5975b2ef37a`.
The ROMs, ELF, raw wire captures and native receipts are in
`Accu64Validation/runs/ae562eac31693b5a94844058553f7a15d69a7dc3db6baa04a04e4fdfb1a02cb6`.
[Fixture and decoder](../rdp.md#wide-imem-with-cached-write-allocation)

## Wide IMEM with a faster cache cadence

Two independent cold direct SummerCart64 NTSC boots passed all 200 WIC3
visits each. The configured ROM SHA-256 is
`308bb1c9b8faa9c52e2698b7814e6366337bb34f67db948992b27e2ee496c630`.
The raw hardware packets are
`c14d320d44507ea47bc48548a5495cfd118bdf35fcfa55b408bc68eac6a8edd2`
and `fa4b999756d36fc31af799fe85c3402834d85418df1a71140736a0a1c197b187`.
The installed demand instruction is at `802721F4`. The 136 control
rows on each WIC3 boot intersect the phase-matched IRQ brackets
from both qualified WIC2 boots, with at most one RSP loop of
difference per row.

| Nominal 48-Count arm | Actual opening gaps | Final opening after release | Release to Cause.IP2 |
| --- | ---: | ---: | ---: |
| Clean-victim LW | 43–63 | 1009–1011 | 736–789 |
| Dirty-victim LW | 48–58 | 1069–1071 | 1007–1067 |
| Clean-victim SW | 45–63 | 1026–1028 | 739–795 |
| Dirty-victim SW | 50–58 | 1073–1076 | 1011–1072 |

All fast arms complete 19 accesses. The nominal final opening is
+912 Count. At the fast cadence the dirty arms run past the next
scheduled deadline in both boots. Every opening timestamp decodes exactly.
Compared at intersecting launch brackets with the 64-Count controls,
48-Count dirty LW delays Cause.IP2 by +47…+172 Count and dirty SW by
+53…+178. Clean LW and SW contrasts against 64 Count all contain
zero. The opening recorder executes between requests, and the
decoded openings preserve the realized spacing.

Both sealed ares bundles pass all 200 functional visits and keep
every fast dirty opening less than one period late. Against the
matched physical brackets, `0ed5592` runs +2…+74 Count late for
dirty LW and gives intervals of −8…+70 for dirty SW. The
shared-window `a1fb928` is −344…−232 Count early for dirty LW and
−353…−238 for dirty SW.

A trace-only replay of `0ed5592` reproduced the WIC3 guest packet
byte for byte. It observes 11–17 Count from a writeback to the
next logged refill for fast dirty LW and SW, 23–30 for the
64-Count controls and 57–65 for the 96-Count controls. These are
native event gaps. The hardware packet measures CPU openings
and the independent RSP post-drain interrupt.

The sealed `a1fb928` manifest SHA-256 is
`8dd6d267470d307ff2899cff49f4fb017df6eedd8c1c095bdc7620119d9d4f41`.
The exact ROMs, ELF, USB wire captures, native packets and
byte-checked ledger are in
`Accu64Validation/runs/0917a2295aa775745d1e63fc61bc4b4a09be48eb49b8a841fea6d0bfed5441f5`.
[Fixture and decoder](../rdp.md#wide-imem-with-a-faster-cache-cadence)

## Wide IMEM with per-access close timing

Two independent cold direct SummerCart64 NTSC boots passed all 200 WIC4
visits each. The configured ROM SHA-256 is
`65d5cb340b99ae0c40931423a310ec6dac2113994df9b879b87753eb644bf04d`.
The raw close packets are
`faf4ef3e6914d24b418d36ffe68771f9ea342de77367dcafdb06d2393ff163c6`
and `ed4ff7c11cd6cc60c2b3fae4eeeea4c916dc973ec3905a9cd0b7e99117aebf5a`.
A separate cold WIC3 run on the same build passed 200 visits and
produced opening packet
`c6a3f5a81893640eceb1e4ff1c6b9dc3db80bc4b38e8c258f94a23a3b2741607`.

The installed demand PC is `802721F4`. The close recorder replaces
the NOP with a subtraction at `80272250`. For each WIC4 boot, all 192
nonquiet rows have intersecting launch and IRQ brackets against
the independent WIC3 run. The signed first-opening brackets are
within two Count and the last-opening brackets within six Count.
The first, last and maximum access values agree with the packed
durations.

| Hardware arm | 48-Count first / max / last access | 64-Count first / max / last access |
| --- | ---: | ---: |
| Clean LW | 21 / 37–38 / 17–18 | 21 / 36–40 / 17–18 |
| Dirty LW | 21 / 33 / 22–23 | 21 / 41–44 / 23 |
| Clean SW | 23 / 37–38 / 19–20 | 23 / 42 / 19–20 |
| Dirty SW | 23 / 33 / 25 | 23 / 41–45 / 24–25 |

Sealed ares `b187e45`, the selected Mupen bundle and the serial Mupen
trial each complete all 200 functional visits in both profiles.
At the fast cadence, the dirty LW access maxima are 25 Count in
all three, and the dirty SW maxima are 26 on ares and 25 on both
Mupen runs. The serial replay has the exact staged component hashes
from the published refill-15, victim-12 and idle-release trial.

The following signed totals cover slots 3 through 12 in the fast
dirty arms. These ten intervals precede the observed post-drain
interrupt in both traces. All 16 phase-matched console visits per
arm contribute. Between-access time is the opening gap from WIC3
minus the access duration from WIC4. This estimate uses independent
captures and includes the sampler and deadline handling.

| Physical minus native | Access total | Estimated between-access total | Opening-gap total |
| --- | ---: | ---: | ---: |
| Ares, dirty LW | +73…+78 | +22…+24 | +96…+101 |
| Ares, dirty SW | +62…+69 | +33…+36 | +98…+103 |
| Serial Mupen, dirty LW | +73…+78 | +22…+24 | +96…+101 |
| Serial Mupen, dirty SW | +72…+78 | +22…+24 | +96…+101 |

The two console ROM profiles, ELF, USB frames, native packets and
per-slot comparisons are in
`Accu64Validation/runs/8c6131bdaba73c626d06f5630f5d76e12c1fe26c825d16893e033fca5408fb42`.
[Fixture and decoder](../rdp.md#wide-imem-with-per-access-close-timing)

## Wide IMEM with one cached CPU demand

Two cold direct SummerCart64 NTSC boots with an Expansion Pak
passed 320 WIS1 visits each. The eight independent cursor taps
on each boot were inside the row, 1,744–2,000 bytes past the
source. Each live demand began with Cause.IP2 clear. The CPU
opening brackets span +290–318 Count from clear-HALT across
the sweep. Eighty-three same-key load openings intersect
between the boots and differ by −1…+1 Count in duration.

The table shows raw load intervals and signed matched contrasts
in Count across both boots. IRQ comparisons subtract co-observed
release-to-IP2 brackets in separate visits. The reference for
each IRQ contrast is the DMA-on register-only visit.

| Placement and victim | DMA-off LW | Live LW | Matched live minus off | Matched LW minus register IP2 |
| --- | ---: | ---: | ---: | ---: |
| Overlap, clean | 22–23 | 28–42 | +6…+20 | +1…+31 |
| Overlap, dirty | 22–23 | 28–42 | +7…+20 | +13…+43 |
| Separated, clean | 19 | 24–38 | +5…+19 | −8…+21 |
| Separated, dirty | 19 | 24–38 | +5…+19 | 0…+31 |

The signed separation effect on live LW is −5…−3 Count.
A 3–4 Count placement difference is also present with DMA off.
Intersecting four-arm dirty-by-DMA load contrasts range from
−1 to +2 Count. The overlapping dirty canary reached IMEM
on two of 26 visits in boot A and zero of 26 in boot B. The
other copy words and settled backing passed on both boots.
In the dry control the public cursor stays at its previous
accepted descriptor after the RSP writes the new addresses.

Under paired lock
`4e7fe75976a0f69949f66e684d8f0b429db5fcf9532b65fbb2d02de06d953734`,
the selected Mupen returns 25–26 Count for both LW paths,
with matched live-minus-off differences of −1…+1. Every cursor
tap reads the terminal address and IP2 is already set before
the live LW. The selected ares and sealed `b187e45` return
25 Count for both LW paths with zero matched difference.
Both expose intermediate cursors. Selected ares's matched
live load visits bracket IP2 83–134 Count early. The sealed
build spans −5…+38 Count from the console across the two
layouts. Both ares builds copy the modified overlap canary
in all 26 live dirty visits. The IRQ, cursor and data witnesses
remain independent of the load interval.

The ROM, ELF, raw USB frames, native packets and phase-matched
comparisons are in
`Accu64Validation/runs/9367a2acf12896956b8692a1daba3d2eaa4e1674802695cbac988119aebff451`.
[Fixture and decoder](../rdp.md#wide-imem-with-one-cached-cpu-demand)

## Wide IMEM single-read cursor sweep

Two cold direct SummerCart64 NTSC boots with an Expansion Pak
passed all 372 WIS2 visits each. Of the 60 cursor visits per boot,
56 matched the other boot's release and opening apertures. Every
matched pair returned the same cursor. One +312 gate in boot B
opened at +314…+316 Count and returned +1,872 bytes. The other
visits at that gate opened at +317…+318 and returned +2,000.
Phase-matched cached loads compared with archived WIS1 differ
by −1…+1 Count. The copied
overlap canary was new on one of 26 live dirty visits in the
first WIS2 boot and zero of 26 in the second.

The address is the raw SP_DRAM_ADDR sample minus the source,
in bytes. Both layouts and both visits are included. The Count
columns bracket the physical MMIO samples relative to release.
The difference column uses intersecting releases and openings.

| Nominal gate | Physical sample Count | Console cursor bytes | Sealed b187e45 bytes | Sealed minus console |
| ---: | ---: | ---: | ---: | ---: |
| 224 | 227–242 | 1,152 | 1,024 | −128 |
| 248 | 251–266 | 1,360 | 1,152 | −208 |
| 296 | 299–314 | 1,744 | 1,616 | −128 |
| 304 | 308–323 | 1,872 | 1,616 | −256 |
| 332 | 335–350 | 2,128 | 1,872 | −256 |
| 464 | 467–482 | 3,280 | 3,024 | −256 |
| 488 | 491–507 | 3,536 | 3,152 | −384 |
| 512 | 515–530 | 3,664 | 3,408 | −256 |
| 560 | 563–578 | 3,968 | 3,792 | −176 |
| 624 | 626–643 | 3,968 | 3,968 | 0 |

The console's public cursor passes the overlapping word at
`0x270a40` within +299…+323 Count. The same bracket for sealed
`b187e45` is +323…+348. For the later page boundary at
`0x271000` the independent samples give +347…+482 on console
and +491…+528 on the sealed build. The brackets span separate
visits. At the console's +560 gate the cursor is terminal and
Cause.IP2 is still clear on both sides of every read. The
register-only controls bracket post-drain IP2 at +582…+597
on console and +591…+609 on the sealed build.

The selected ares under the same WIS1 lock is 80–512 bytes
ahead at matched pre-terminal console taps. The selected Mupen
has reached the terminal cursor and asserted IP2 before the
earliest sample. Both selected stacks and the sealed ares
completed all 372 visits with zero guest flags. The cursor
brackets, copied donor word and completion flags measure
separate effects.

The ROM, ELF, raw SC64 frames, pinned emulator receipts and
phase-matched comparisons are in
`Accu64Validation/runs/57469596820c877352f7ce10e2cc48d9b70785c0fd7bd2c863680c176d4519bf`.
[Fixture and decoder](../rdp.md#wide-imem-with-one-cached-cpu-demand)


## Wide IMEM refill and cursor phase sweep

Two independent cold SummerCart64 NTSC boots with an Expansion
Pak passed all 432 WIS3 visits each. The WIS2 source and resident
RSP program are identical. Both original demand/victim placements
use clean cache lines. The release instruction addresses and
the Count, LW and XORI sequence at the demand slot are identical
to WIS2 in the installed scratch image.

The 27 programmed stops each advance by two warmed CPU clocks.
The observed LW opening labels measured from the before-HALT
Count stamp cover every Count from +292 through +312 at each
placement across the two boots. All 216 four-arm cohorts have
intersecting release, beam and access openings. In 32 cohorts
all four observed before-HALT-relative opening labels agree
exactly. The CPU access itself has no SP MMIO in its bracket.

| Programmed gate | Public SP progress | Live minus off LW | Measured LW opening from release |
| ---: | ---: | ---: | ---: |
| +289 | 1,616 bytes | +8…+9 Count | +287…+289 Count |
| +290 | 1,744 bytes | +7…+8 Count | +288…+290 Count |
| +292 | 1,744 bytes | +5…+6 Count | +290…+292 Count |
| +293 | 1,744 bytes | +18…+20 Count | +291…+293 Count |
| +303 | 1,744 bytes | +9 Count | +301…+303 Count |
| +304 | 1,872 bytes | +7…+8 Count | +302…+304 Count |
| +306 | 1,872 bytes | +6…+7 Count | +304…+306 Count |
| +307 | 1,872 bytes | +18…+20 Count | +305…+307 Count |

The CPU delay rises three programmed gates after each change
in the sampled public cursor. Positive SP progress is a
separate read. Its raw brackets allow comparison without
assuming a clock for internal grant or cursor publication.

Absolute dry LW durations are 22–23 Count for the original
same-region placement and 18–19 for the remapped placement.
Their live durations are 28–42 and 24–38 Count. The signed
remapped-minus-original interaction on their live-minus-off
timings spans −2…+1 Count across all 108 matched placement
cohorts. The live LW arms bracket the drain IP2 at +596…+613
and +589…+604 Count, respectively.

Under the archived WIS2 lattice fit and its original dry
bands, the individual WIS3 LW apertures still admit all 13
previous 60-master-tick phase/acquisition combinations.
Conditioning that same fit on a common opening inside the
intersection of the four matching read brackets leaves
nine combinations with zero residual. Acquisition remains
4 or 5 Count in those combinations. The full raw brackets
and the conditional fit are retained separately.

Selected ares and Mupen64Plus under `3d012faa…` each pass
432 functional visits. Ares gives 25 Count for every LW and
a zero live-minus-off contrast. It reports 1,872, 2,000 or
2,128 bytes on the live cursor visits. Mupen64Plus gives
25–26 Count for each LW and a signed −1…+1 contrast. Its
live SP cursor is terminal in all 108 visits.

The original WIS2 selector passed all 372 visits on this
ROM. Its matched comparisons with the two archived WIS2
cold boots reproduce all 50 and 52 overlapping cursor
values and keep the matched CPU timing within one Count.

The exact ROM and ELF, SC64 wire frames, host decoder,
the archived fit input and native receipts are in
`Accu64Validation/runs/89340dfc0fd82980f40d7024c546bb5fb7a3a7a0d04727c3ded94511a392f207`.
[Fixture and decoder](../rdp.md#wide-imem-refill-and-cursor-phase-sweep)

## Wide IMEM source phase

Both direct SummerCart64 cold boots of WIS4 passed 432 visits.
The original-source WIS3 selector also passed 432 visits on a
separate cold boot of the same build. The installed CPU and RSP
instruction images match the original WIS3 archive byte for byte.
The source hashes match across the two physical starts. All 216
relocated four-arm cohorts have overlapping observed apertures.
Each relocated boot shares 84 same-delay four-arm cohorts with
each of the original-source boots, all with intersecting apertures.

| Public cursor step | WIS3 bytes from source | WIS4 bytes from source | WIS3 cursor / refill programmed gates | WIS4 cursor / refill programmed gates |
| --- | ---: | ---: | --- | --- |
| `0x270a00` | 1,744 | 1,680 | +290 / +293 | +289 / +292 |
| `0x270a80` | 1,872 | 1,808 | +304 / +307 | +304 / +307 |

The first cursor and refill steps both move one programmed Count
earlier. At +291 to +292 in WIS4 the live-minus-off LW cost
rises from +5…+6 to +18…+19 Count. At +306 to +307 it rises
from +5…+6 to +18. The three-step separation is in programmed
gate labels. The independent MMIO access brackets overlap the
neighboring LW openings and do not resolve a three-Count
internal delay. Source-relative progress changes by 64 bytes
at both matched page-relative positions.

The selected ares and Mupen64Plus builds under `3d012faa…`
pass all 432 functional visits. Selected ares gives zero signed
LW delay and its earliest live cursor already reads `0x270a80`.
Selected Mupen64Plus gives −1…+1 Count and returns the terminal
cursor in all 108 live cursor arms. The raw packets retain
absolute timing, returned addresses and phase-matched contrasts.

The scoped ROM SHA-256 is
`c37f7711db0d9713366126e82b8eee53710992056a8d410da81e0132b5f42dc4`.
The ROMs, raw wire frames and exact build receipts are in
`Accu64Validation/runs/e61cd8cb10361331f15da19180ea7e8f2913cd45a397c5aff81d495a84baf00b`.
[Fixture and decoder](../rdp.md#wide-imem-source-phase)

## Shaded 0D image-read and Z under AA0 scanout

Two independent direct SummerCart64 cold NTSC boots passed
all 48 visits each. Every paired offer has intersecting release
and final-END brackets. The 48 visits on each boot reproduce
the producer ledger, command hashes, colors and depths of
the original narrow-long far-clear linear case. The separately
cold-booted blank profile keeps both of its original layouts
and passes all 48 visits. The combined ROM uses the unchanged
172-byte RSP producer and the original physical color, depth
and scanout addresses `1AF020`, `1BF820`, and `1D0000`.

Ranges are signed visible-minus-H_START-zero Count, formed
within each reciprocal visit and then pooled across both boots.
Each row contains six phase-matched comparisons.

| Halfline | Image read | Z | Terminal CURRENT | Raw MI.DP |
| ---: | --- | --- | ---: | ---: |
| 114 | Off | Off | +8,003…+11,259 | +8,498…+11,285 |
| 114 | On | Off | +20,123…+37,888 | +21,153…+37,891 |
| 114 | Off | On | +22,625…+37,987 | +23,366…+39,007 |
| 114 | On | On | +17,008…+42,449 | +18,035…+42,448 |
| 242 | Off | Off | +7,981…+9,560 | +8,488…+10,021 |
| 242 | On | Off | +20,107…+23,027 | +20,112…+24,048 |
| 242 | Off | On | +26,312…+32,514 | +27,342…+33,543 |
| 242 | On | On | +28,007…+75,263 | +28,869…+76,282 |

At halfline 114, the terminal CURRENT interaction between
image read and Z in the visible penalty stays negative in
each matched visit. At 242 it takes both signs across the
matched visits. The decoder retains the individual clocks,
unread checkpoints and per-visit interactions.

Both selected engines under lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`
complete all 48 visit and render checks, with all 24 phase
pairs available. They retain consumer contrasts spanning zero
and miss the paired timing grade.

The exact console packets, ROMs, ELF, verification of the
original command and output witnesses, and native receipts are
in `Accu64Validation/runs/28e4336af14c2b3ce55026f18d4766781e37a2107a093061131c2bb863df72ed`.
[Fixture and decoder](../rdp.md#shaded-0d-image-read-and-z-under-aa0-scanout)

## Empty END before the first data qword

The EST1 scope of #1146 completed eight visits on each of two
independent cold direct SummerCart64 NTSC boots with an Expansion
Pak, four neutral controllers and libdragon `e356bf3f56f7`.
The configured ROM SHA-256 is
`3dc21173b8482c6c2af63b72bf50df0cae37ec3d6ff9abb53251a211b217ddb8`.
The raw packet SHA-256 values are
`5d1317e31b7ee7907c4ef5c56c809280b5b90a0668f39430798a28e142391558`
and `1724cc0ca3d99e6d0b2da3ba05c478098692a6294ed80f38d2da051aee8fc4ce`.

| RSP launch arm | Empty acceptance after release, Count | First data acceptance after release, Count | First terminal CURRENT after release, Count |
| --- | ---: | ---: | ---: |
| Resident data | 706–1,003 | 1,853–2,059 | 1,888–2,040 |
| Initial 512-byte DMEM DMA | 809–995 | 1,956–2,319 | 1,991–2,300 |

Every visit observed the drained old range before release and the
accepted empty range before the single-qword offer. Reciprocal
resident and DMA arms intersect at both measured beam apertures.
The accepted data END and terminal CURRENT brackets overlap on
every console visit. The exact release, first sample and interrupt
witnesses are retained separately, including the CPU-appended
FullSync and ACK.

The selected ares device objects under
`d5950c19e080a331e3627f7467204eb9e70fe9460599b2a284a18a5d0c0207ae`
overlap both cold packets for all 16 phase-matched empty, data and
fetch comparisons. The selected Mupen bundle finishes all eight
visits with the first data END already visible in the first CPU
sample. Its empty acceptance is unobserved, and its signed data
acceptance bounds are −2,322 to −1,621 Count against the console.
Those results apply to the authored drained-predecessor workload.
The tutorial launch and the serial-DMA live predecessor remain
independent comparisons.

The ROMs, ELF, USB frames, signed comparisons and source bundle are
retained under
`Accu64Validation/runs/836d9d35389782e60c5218e8a3f3c7cb3b8fc0514d11bc0eafea5bfc68a51980`.
[Fixture and decoder](../rdp.md#empty-end-before-the-first-data-qword)

## Within-draw surface publication

Two independent direct SummerCart64 cold boots on an NTSC N64 with an
Expansion Pak completed all 36 RWP1 visits. The configured cartridge
has SHA-256 `bbdd93e8c268c7e9edbaae759160ef53eed2dee621f69880868d4becadf1e59e`.
The raw packet SHA-256 values are
`4f34711d12b4590093c2849e2506f4fa7c1b64ba40a5f89397eff7a607280113`
and `622a28f84528738502491aa953ded81c0c424b9a947de4a014ae02d72969c486`.

Each boot had all 32 relevant exact CURRENT cuts with surface reads.
With PIPE_BUSY set and raw MI.DP clear, the eight-draw list showed
row 10 at `3800` and rows 22 and 59 at `3900` at START+640. At
START+800 those rows showed `3700 / 3800 / 3800`. In the isolated
draws, row 10 published the corresponding depth and color `b801`
while the later rows still showed clear depth `fffc` and color `296b`.
The one-draw depth-write brackets put row 22 after row 10 by
9,186–12,904 Count and row 59 after row 10 by 40,067–51,182 Count
across both scanout states and read orders. These are CPU observations
of publication and bracket command fetch separately.

In the eight-draw busy interval, adding the uncached surface reads
raised raw-DP time by 21,924–23,783 Count with H_START closed and
29,793–33,740 Count with scanout visible. The two read orders and the
no-surface-read controls share the same final images. The packet
retains the individual Count, CURRENT, STATUS and raw MI brackets and
the final render hashes, guard and ACK witnesses.

The historical candidates both match 182 of the 192 cuts against the
union of the original console observations. At the other ten cuts
both differ by the same `0x100` on row 10. The supplied Z-mode
receipts and their original console packets are preserved alongside
the new scope. The mailbox replays used rebuilt ares and Mupen
publication candidates. They completed 36 visits each and observed no
matched partial-write cuts. The native receipts record their separate
build identities and timing observations.

The raw packets, ROM, ELF, decoded comparisons and source bundle are
retained in the Accu64 validation archive under
`47dcbe3dd1a0148ed303d6e171cf6b0e8c7adc4d0d3dd783e7cb286f3a8b804a`.

## Uncached halfword and word return during raster work

The RWL1 cold scope ROM has SHA-256
`2d897cd975e144e11030d366d11609843a00437102f154bc1f5fbb1613307c62`.
Two independent direct SummerCart64 NTSC Expansion Pak boots completed
96 visits each with zero guest flags. The raw packet SHA-256 values are
`745ea9cf7c8a0900a7c7bf4878acae56d1b76a1644b263fd96349aa3166d826e`
and `697f33c07d4bd7fa81359d823a739af1195be0734b1ab7ddbe15eea3718eca4c`.

| DPC state and VI horizontal aperture | LHU Count | LW Count | Signed LHU minus LW |
| --- | ---: | ---: | ---: |
| Idle, closed | 17–18 | 17–23 | −5 to +1 |
| Idle, visible | 17–24 | 17–18 | −1 to +7 |
| Painting, closed | 23–26 | 23–27 | −4 to +2 |
| Painting, visible | 23–32 | 23–31 | −7 to +9 |

All 16 width pairs per row intersect their measured beam-opening
brackets. The register-only control is 1–2 Count in every cell.
The guest requires at least 16 Count for each read return and grades
the actual DPC state independently. The decoder retains narrower
phase-matched timing bands with signed residuals.

The timing bodies start at `8008BDE0`, `8008BE00` and `8008BE20`
for the register control, LHU and LW. The two-line gate starts at
`8008BDA0`. The three bodies occupy separate 32-byte I-cache lines,
with identical Count and dependent XORI positions. The tag word is
at physical `793430`. The previous #1477 overlay's 39 functions
retain their original addresses and bytes.

Under lock `0af972b991a9bdccd07cdfeacc0175a946398ab0f2f4a91554bf8b7026e60551`,
the sealed Mupen bundle and ares sealed device objects both take
1–2 Count for LHU. The sealed Mupen bundle also takes 1–2 Count for LW
and has already drained in all scheduled paint visits. The rebuilt
halfword trials take 22–23 Count idle and 25–26 during paint on both
engines. Both trials remain 4–6 Count late on the quiet closed LHU
rows, and the Mupen LW remains 1–2 Count. The ares trial passes the
guest read-return and device-state checks while both trials retain
phase-matched LHU deviations.

The ROMs, ELF, raw packets, source bundle and signed native
comparisons are in the validation archive under
`6ec223115c6894b6f75096b3a6b41d344239a05cd10f3accff55483f64e0ceac`.

### Phase-conditioned RWL2 scoring

RWL2 keeps the same tagged address, parked list and 96-visit forward
and reverse order. The scoped ROM SHA-256 is
`32784af59363bd244622b151514767f70559b663550c98e48049d6932029d850`.
The sampler primes the target row after warming its instruction and
sample cache lines. It brackets the VI edge and uses the shared
DPC-derived Count origin to place the END offer and read. It recovers
the CPU-clock parity at both ends of each timed bracket. The closed
arm crosses an empty field and closes both display windows while
leaving the VI beam running. Active visits require CURRENT at
START + `0x280`, PIPE_BUSY and no DP interrupt on both sides of the
load. FullSync, the drawn pixels and the untouched guards are separate
checks.

A fresh RI BANK change anchors the refresh projection. NTSC video
timing and the preceding change, when observed, constrain the
projection. The END bracket through the load's closing Count must fit
inside the same line, from 224 to 2304 Count after the projected
opportunity with a 20 Count allowance per elapsed line. Refresh stays
enabled and the sampler leaves RI alone from the END offer through
the drain. Each load is matched within its pass to the corresponding
register sham, and each live load to its idle load at the same deadline,
CPU/RCP residue and VI setting. The measured beam-age brackets must
intersect and END-relative ages must agree within four Count.

| Scanout fetch | Idle LHU or LW, CPU clocks | Active LHU or LW, CPU clocks | Sham-adjusted active minus idle, CPU clocks |
| --- | ---: | ---: | ---: |
| Closed | Exactly 35 or 36 by phase | 44–54 | +6 to +20 |
| Open | Phase-specific idle minimum to 64 | 44–86 | +4 to +44 |

The sham is exactly three CPU clocks in both arms. The closed idle
values in opening phase order are `36, 35, 36, 36, 35, 36`. The active
bands allow for the raster request's remaining placement uncertainty
within the bracketed offer. The visible arm allows additional VI delay.
The guest scores every absolute return and each signed matched effect.

Two direct SummerCart64 NTSC Expansion Pak boots and a warm run after
`1477/04` passed all 96 visits each. Closed active loads took 46–50 CPU
clocks, with a matched increase of 10–15 clocks for both widths. Open
active loads took 46–74 clocks, with matched increases of 6–27 for LHU
and 6–23 for LW. An independent cold control delayed the END offer by
three Count at the same RCP phase and kept the same beam deadlines. It
passed all visits, including closed active returns up to 53 CPU clocks
and matched increases up to 18. Both plain `1477` and `1477/04` passed
their hardware holdouts.

The sealed ares `9b33553a91` and Mupen `994ec1b81f` replays used the
same scoped ROM and EEPROM seed. Both completed 96 visits. Both took
35–36 CPU clocks for the closed active loads with zero matched raster
cost, tripping the absolute and paired timing checks. Mupen also
reported CURRENT at START + `0x268`. The raw packets, native build
identities, ROMs and receipts are in the validation archive under
`rdp-read-width-active-grade-scoped`.

## Queued AI and wide IMEM DMA at one cached refill

Two independent cold direct SummerCart64 boots of WIA1 completed
all 320 visits each. They used an NTSC N64 with Expansion Pak and
the isolated 4 Kbit EEPROM seed. The fixed CPU LW at `0x80272168`
read physical `0x276a40` with clean victim `0x570a40`. Every cache,
backing, DMA payload and interrupt guard passed.

The table gives absolute CPU bracket durations in CP0 Count.
Early offers and the delayed-offer control are separate.

| AI placement and offer | CPU only | CPU + AI | CPU + SP | All three |
| --- | ---: | ---: | ---: | ---: |
| `0x275800`, early, different page | 22–23 | 22–23 | 32–34 | 34–35 |
| `0x276800`, early, same page | 22–23 | 18–19 | 32–34 | 34–35 |
| Either placement, delayed until after the LW | 22–23 | 22 | 34–35 | 34–35 |

The signed interaction subtracts the sum of the two isolated
changes from the all-three change. The table uses intersecting
beam and CPU openings, RSP releases, and, for the live AI pair,
both LEN offer brackets and the age since the first offer.

| AI placement and offer | Matched cohorts | AI minus CPU | SP minus CPU | All three minus CPU | Interaction |
| --- | ---: | ---: | ---: | ---: | ---: |
| Early, different page | 13 | −1…0 | +10…+12 | +11…+12 | 0…+2 |
| Early, same page | 10 | −4 | +10…+12 | +12…+13 | +4…+6 |
| Delayed, both placements | 8 | −1…0 | +11…+12 | +11…+13 | 0…+2 |

With early same-page PCM, the 4-Count reduction of the isolated
AI arm disappears when SP is live. The five same-page cohorts
with common openings for all three independent register taps
give +4…+5 Count of interaction. Each boot read BUSY at all 64
SP_STATUS cuts and `0x270a00` at all 64 SP_DRAM_ADDR cuts, 1,744
bytes into the row. The delayed AI_LEN taps all read zero.
Each boot's early AI_LEN taps read 496 in 13 visits and 488
in 43. The standard-rate scout localized the first observed
post-prefill change near a 2,688-Count lead. The focused
captures retain both values in the transition region and
confirm the FIFO's active and queued state after the main
aperture.

Under reference lock `3d012faa…`, ares `3cda318` completed all
320 visits with 25 Count for every demand, zero interaction
and a public SP cursor 2,000 bytes into the row. The selected
Mupen64Plus stack completed all 320 visits with 25–26 Count
for the demand. Its 64 status taps read idle and all 64 cursor
taps were already terminal, triggering the overlap guard
while the settled payload and backing checks passed.

The scored and scoped ROMs, SC64 wire frames, decoder, exact
native receipts and signed comparisons are in
`Accu64Validation/runs/248f907da4a5432e51f04ce6a5d132f27bb6ef2efd371751f83b0d2212978f2d`.
[Fixture and decoder](../rdp.md#queued-ai-and-wide-imem-dma-at-one-cached-refill)

## Cached refill after one RSP source beat

Two cold direct SummerCart64 boots of WIR1 on an NTSC N64 with
an Expansion Pak each completed all 48 visits. Every visit
passed the tag, word, cursor, idle AI and interrupt guards.
Both words sampled by the RSP before the completion signal
matched the settled DMEM contents. The CPU demand opened
8–96 Count after the first positive Cause sample in the live
arms, at 60–148 Count from the measured prime return.

Each boot contributed eight live-minus-dry pairs per source
with intersecting prime, release and demand openings.
All 48 same-key comparisons between the two boots had
intersecting openings and differed by at most one Count.
The absolute durations and signed contrasts are in CP0 Count.

| RSP source relative to the demand | Dry, either boot | Live, either boot | Live minus dry, cold A | Live minus dry, cold B |
| --- | ---: | ---: | ---: | ---: |
| Same page, `0x276c40` | 18–19 | 18–19 | −1…+1 | −1…+1 |
| Different page, same 1 MiB range, `0x277440` | 18–19 | 22–23 | +3…+5 | +3…+4 |
| Different 1 MiB range, `0x476c40` | 18–19 | 18–19 | −1…+1 | −1…+1 |

At the latest gate, the different-page live arm still adds
+3 Count on cold A and +4 on cold B relative to its dry control.
For the different-page move, subtracting the same-page
live-minus-dry contrast gives +2…+5 on cold A and +3…+4 on
cold B. The different-region interaction spans −2…+1 and
−1…+1. The repeatable delay survives past the RSP's local
payload check and interrupt. These placements establish the
contrast at the tested addresses.

Both native stacks under lock `3d012faa…` pass the guest
guards. Ares measures 25 Count throughout, with signed zero
for every live-minus-dry pair. Mupen64Plus takes 25–26 Count,
with matched different-page live-minus-dry results of −1…0.
Compared with the physical different-page live arms, ares is
+2…+3 Count slower and Mupen64Plus +2…+4 at matched openings.
The other arms are +6…+7 on ares and +6…+8 on Mupen64Plus.
These timings remain observations in the raw packet and decoder.

The scored ROM, scoped ROM, ELF, both SC64 wire captures,
native build receipts and per-aperture signed comparisons are
in `Accu64Validation/runs/30941e78c081464adf452812e49833d547789efd8130fafd779372300f66a489`.
[Fixture and decoder](../rdp.md#cached-refill-after-one-rsp-source-beat)

## Dry IMEM refill address crossover

Two independent direct SummerCart64 NTSC boots with an
Expansion Pak completed all 96 WIX1 trials each. Every visit
passed the prepared and final tag, donor and target backing,
disabled DMA, and IRQ/ACK checks. The result at each address
group is the same in both boot envelopes.

| Physical demand | Prepared victim addresses | SC64 clean LW | SC64 dirty LW | Both ares builds |
| --- | --- | ---: | ---: | ---: |
| `0x276a40` | `0x270a40`, `0x570a40` | 22–23 | 22–23 | 25 |
| `0x476a40` | `0x270a40`, `0x570a40` | 19 | 19 | 25 |
| `0x676a40` | `0x270a40`, `0x570a40` | 19 | 19 | 25 |
| `0x270a40` | `0x276a40` | 22–23 | 22–23 | 25 |
| `0x570a40` | `0x676a40` | 19 | 19 | 25 |

At intersecting openings, moving demand from `0x276a40` to the
two higher targets saves 3–4 Count in all 54 pairs. The 26
comparisons between the higher targets give zero. All 37
fixed-demand victim relocations and 46 matched dirty-minus-clean
pairs give zero. Three four-arm cohorts share all opening
brackets and give zero demand-by-victim interaction. The
25 matched comparisons with the respective archived WIS2
dry arms give zero Count change. A separate cold WIS2 control
on this ROM passed 372 visits. All 55 matching cursor windows
returned the same addresses as the archived control. Its
matched live and dry LW durations are within one Count.

The device objects from ares `3cda318` and sealed `b187e45`
produce identical WIX1 packets with the EEPROM-seeded packet
frontend. In phase-matched comparisons their 25-Count refill
is +2…+3 Count on the 22–23 Count group and +6 Count on the
19 Count group. The pairwise result follows the demand address
across the tested victim and dirty-state changes. Address groups
describe these physical placements.

The scored and scoped ROMs, raw captures, signed contrasts and
native receipts are in
`Accu64Validation/runs/37542f716bd6dc5456abc67707903dd89129a318e313006491645870790dfd3d`.
[Fixture and decoder](../rdp.md#dry-imem-refill-address-crossover)

## Dry IMEM refill after an uncached predecessor

WIX2 uses one fixed clean or dirty victim at `0x570a40`.
The demand LW remains at `0x802721e0`. Both CPU brackets use
warmed code with the same launch schedule, the SP RD_LEN offer
is a NOP, and VI is at halfline 192 with H_START closed and
V_START empty.

Two independent direct SummerCart64 NTSC boots with an
Expansion Pak each passed all 168 visits and the tag, backing,
loaded value, SP and interrupt guards. The absolute demand
brackets are the same on both boots.

| Demand | Disjoint predecessor | Same-page predecessor |
| --- | ---: | ---: |
| `0x1a6a40` | 18–19 | 18–19 |
| `0x1e6a40` | 18–19 | 18–19 |
| `0x276a40` | 22 | 18–19 |
| `0x3fea40` | 18–19 | 18–19 |
| `0x400a40` | 18–19 | 18–19 |
| `0x476a40` | 18–19 | 18–19 |
| `0x676a40` | 18–19 | 18–19 |

At `0x276a40` both predecessor placements take 21–22 CP0
Count, then the demand opens 41–42 Count after their close.
All four pairs at each gate on each boot have intersecting
predecessor and demand openings.

| Demand gate since release | Cold A, same-page minus disjoint | Cold B, same-page minus disjoint |
| ---: | ---: | ---: |
| +288 | −4…−3 | −4 |
| +300 | −3 | −4…−3 |
| +312 | −4…−3 | −4…−3 |

The 11 pairs with exactly equal measured return-to-demand
age also save 3–4 Count. For the other targets all 78 matched
same-page-minus-disjoint pairs are within one Count, including
the two closest to 4 MiB. The `0x400a40` minus `0x3fea40`
comparison spans −1…+1 for both predecessor treatments.
Every matched dirty-minus-clean comparison is within one
Count. The measured reduction at `0x276a40` depends on the
preceding access at fixed target and victim.

The ares `3cda318` and `b187e45` device objects completed all
168 visits with the EEPROM-seeded packet frontend. Their
packets are byte-identical, SHA-256
`002caa150df48840f73b2e68ae20c26b8ea956e89dc27a2dc22464f60b62b468`.
The uncached load took 18 Count and the cached demand took
25 Count at every address with either predecessor. For each
physical boot, 97 matched native comparisons give +3 Count
for the 22-Count demands and +6…+7 for the faster demands.

The original WIX1 selector ran separately on the same
integrated build. All 96 visits passed. All 57 opening-matched
comparisons per archived console boot have identical refill
durations. The ares `3cda318` replay of WIX1 also gave 25 Count
on all 96 visits.

The scored and scoped ROMs, raw USB captures, exact emulator
identities and per-phase signed comparisons are in
`Accu64Validation/runs/5390e3f0771b0467132bc9fb8321758c4b6ebe2ee74d8cae18095812da1d46a5`.
[Fixture and decoder](../rdp.md#dry-imem-refill-after-an-uncached-predecessor)

## Matched RGBA16 fill pacing across scanout modes

Two direct SummerCart64 cold NTSC boots each pass all 48 FEP1 visits.
The single and paced arms use the same eight 320×240 fills, one render
target at `0x1F4580`, command arena at `0x219D80` and private scanout
at `0x1CED80`. Command hash, five color words, both adjacent guards
and DP acknowledgment agree on every visit. The CPU's END store
and observer load are fixed at `0x801AB778` and `0x801AB7A8`.

Enabled arms launch at live halfline 192. The stopped arms record
a real halfline-192 anchor, stop the pixel type and wait the measured
upper field bound, 783,562–783,564 Count across the two boots.
VI_CURRENT reads zero at the stopped offers. Every raw-MI comparison
has intersecting first-offer apertures against the live or elapsed
beam anchor as appropriate.

| Settled VI state | Single raw DP from first/final END | Paced raw DP from first END | Paced raw DP from final END |
| --- | ---: | ---: | ---: |
| Pixel type disabled | 265,576–265,604 | 265,595–265,644 | 259,457–259,507 |
| RGBA16, H_START closed | 267,646–267,714 | 267,682–267,732 | 261,545–261,595 |
| RGBA16, visible | 310,900–311,036 | 310,882–310,986 | 304,745–304,849 |

From first END, the signed paced-minus-single intervals are
−9 to +68 Count with pixel type disabled, −32 to +86 closed and
−154 to +86 visible. Closed adds +2,038 to +2,138 Count over stopped.
Visible adds +43,150 to +43,390 Count over closed. The latter
matches the settled positive contrast in the current #378 control.
The earlier negative-contrast pacing captures retain their separate
launch conditions and historical calibration. #379 and #386 retain
their own geometry, schedules and grades.

The CURRENT visitors first see the terminal address +53 to +93
Count from single END and +5 to +46 from the final paced END.
Within their own visits, CMD_BUSY and PIPE_BUSY clear brackets
also retain the independent Cause.IP2 bracket. The extra DPC reads
delay Cause relative to the raw-MI visitor by +3,988 to +7,322 Count
in phase-intersecting cohorts. The separate raw-MI timings in the
table use the MI-only observation schedule.

The pinned ares replay completes all 48 visits. Its raw DP from first
END is about 271,000 Count stopped and 318,800 with either enabled
mode. Its visible-minus-closed intervals span zero on both schedules.
The selected Mupen replay completes every visit and matches settled
colors and guards. Its raw DP arrives within 5–37 Count of the final
END and its 12 CMD_BUSY visitors have a left-censored clear.

The scoped ROM SHA-256 is
`ee603f9f4807c8f25962cc8cb48ef879be511b27a6ae556b3ad49ea05e17273d`.
Raw console and native packets, signed observations and legacy
layout checks are retained under integrated ROM SHA-256
`63764992a80e72bfd175f99c35255c02865608d8de83498b14b9e5a828890413`.
[Fixture and decoder](../rdp.md#matched-rgba16-fill-pacing-across-scanout-modes)

The integrated ROM passes the 1,090-row cold Default and warm ALL
batches, including #378, #379 and #386. Both batches pass the strict
#1157, #1158 and #1163 control decoders. The #1157 decoder now
cross-checks the mixed-scoring final-offer and completion records.
The same checks pass on the archived main capture and retain the
older transcript format and timing bands.

## RGBA16 fill geometry and render stride

Two direct SummerCart64 cold NTSC boots each pass all 360 FEG1
visits. The command interval is `0x219D80–0x219E68`, the color
base is `0x1F4580`, and the scanout origins are `0x1CED80` and
`0x22ED80`. The first scanout plane ends at the color base.
The second is disjoint from that plane and from the render surface.
Both have the same low 11 address bits. All 2,232 signed comparisons
have intersecting realized opening brackets across the two boots.

The table gives first END to raw MI.DP in Count, with the adjacent
origin and VI stopped. Each entry spans the four reciprocal
observations across the two boots.

| Rectangle | Render stride | One draw | Two draws | Eight draws |
| --- | ---: | ---: | ---: | ---: |
| 320×240 | 320 | 33,538–33,588 | 66,676–66,726 | 265,576–265,604 |
| 320×224 inset | 320 | 31,324–31,352 | 62,230–62,276 | 247,918–247,946 |
| 64×64 | 320 | 2,226–2,258 | 4,063–4,092 | 15,124–15,174 |
| 256×16 | 320 | 2,151–2,179 | 3,932–3,960 | 14,548–14,576 |
| 64×64 | 64 | 2,151–2,183 | 3,932–3,964 | 14,512–14,540 |

At eight draws, the 64-minus-320 stride contrast for the same
64×64 rectangle is −662 to −584 Count stopped, −658 to −602
closed, and −734 to −652 visible with the adjacent origin.
The equal-area strip minus the stride-320 square is −626 to
−548 Count with VI stopped. The separate CURRENT observers
give −38 to +38 for the stopped stride contrast and −38 to +39
for the stopped strip contrast.

With visible scanout, adjacent minus distant at eight draws is
−5,067 to −4,761 Count for 320×240, +494 to +572 for the
stride-320 square, and +508 to +608 for the stride-64 square.
The corresponding stopped contrasts all intersect zero.
The command and color addresses stay fixed in those comparisons.
The eight full-size draws with the adjacent origin retain the
FEP1 command checksum and its one-offer ranges in stopped and
closed VI. In visible VI, the FEG1 range is 310,882 to 311,035
Count. The separate terminal CURRENT brackets for the same
three modes are 54–93, 54–93 and 53–93 Count from END.

Pinned ares and Mupen both pass all 360 guest checks. For the
eight-fill stride and visible placement contrasts above, all
their signed ranges intersect zero. The ares host mailbox wait
was extended to finish the full matrix with its device objects
unchanged.

The scope ROM SHA-256 is
`ea7f6f36148eab05f351be26c7894d19fc3f7c8ba1f7fb0abd90a550a2d21ae5`.
Raw captures, all signed comparisons, native results and layout
proofs are archived under integrated ROM SHA-256
`e29599bb4542f61fb6978390312cdce4b2a40ad3151b67bc0035e3be87f40e27`.
[Fixture and decoder](../rdp.md#rgba16-fill-geometry-and-render-stride)

The FEP1 selector passes all 48 visits in a separate cold boot.
The integrated 1,090-row Default and warm ALL batches have no
failures, unexpected skips or changed verdicts from main. Both
batches pass the strict #1157, #1158 and #1163 controls.

## RGBA16 fill PipeSync overlap

Both direct SummerCart64 cold NTSC Expansion Pak boots pass all
96 FPS1 visits. All drawing visits finish with the same 320×240
RGBA16 image, and the no-draw visits preserve the sentinel. Commands, adjacent
guards, and DP acknowledgement pass in every visit. The primer
enters with DPC STATUS `0xA8` on the first visit of each boot and
`0x80` thereafter. It settles at `0x80` in all 192 visits. The first
fixture attempt had rejected that initial PIPE_BUSY bit before the
primer could drain it. The rejected packets and exact ROM are
retained in the archive.

Terminal CURRENT falls within +54…93 Count from the timed END
throughout the hardware matrix. All 192 paired contrasts and 96
four-arm interactions have a common opening aperture. The table
shows signed raw MI.DP intervals for adding the eight later
PipeSyncs at a fixed leading-slot choice.

| Identical fills | Leading slot is NoOp | Leading slot is PipeSync |
| --- | ---: | ---: |
| 0 | +230…291 | +272…328 |
| 1 | +242…320 | +260…316 |
| 8 | +225…338 | +238…316 |

Every later-slot pair is positive on both boots. The same-RI
subsets span the same ranges. Each paired four-arm raw MI.DP
interaction between fill counts spans zero. The later-slot
delay is present with zero draws. The measured apertures leave
any draw-dependent change in that delay unresolved.

Adding just the leading PipeSync with later slots populated
delays raw MI.DP by +9…66 Count in all eight no-draw pairs.
Those pairs have matching opening apertures and different
RI-before snapshots. With one draw and the later slots
populated, the raw interval is −14…+64 Count. The separate
Cause.IP2 interval is +7…65 Count in all eight pairs with
matching RI-before. With the later slots replaced by NoOps,
the raw intervals for zero, one and eight fills are −32…+28,
−10…+46 and −27…+82 Count, respectively. The archive retains
the signs and apertures of every pair.

Pinned ares and Mupen both complete 96 visits with exact
framebuffer data. Their signed later-slot contrasts span
zero. Ares flags 32 no-draw visits because its first Cause.IP2
sample is already high. The primary CURRENT and raw MI.DP
brackets remain available there.

The scope ROM SHA-256 is
`2afd20c1ff71a731e6e0909a0ed804509521bab23b041146cacc428d084f1e82`.
The raw packets, [fixture and decoder](../rdp.md#rgba16-fill-pipesync-overlap),
exact component receipts and signed intervals are archived under
integrated ROM SHA-256
`775aaaa652890c37ebe2df1580c846342d86bfb8acc7f93be925ab1b3c5c9191`.
The integrated cold Default and warm ALL runs each pass all
1,090 rows with zero verdict changes, including the strict #1157,
#1158 and #1163 diagnostics. Separate cold holdouts pass all 360 FEG1
visits and all 48 FEP1 visits.

## RGBA16 fill mode and scissor

The [FMS1 #378:4 scope](../rdp.md#rgba16-fill-mode-and-scissor) uses the
FEG1 mapped sampler at half-line 192 and RGBA16 stride 320. It crosses
the plain and alternate OtherModes words, full-height and inset
scissors, two inks with H_START closed, and stopped and visible VI
controls. It covers isolated clears at two physical addresses, edge
bands and their combined train with one FullSync. It retains terminal
CURRENT and raw MI.DP in separate visits.

Both direct NTSC SummerCart64 Expansion Pak boots passed all 320
visits. All 944 signed comparisons on each boot had intersecting
realized offer apertures. With H_START closed the alternate mode
added +8…+64 Count for the first 224-row clear and +58…+136 Count
for the train at raw MI.DP. The signed inset-minus-full difference
was −28…+28 Count for the first clear and −50…+50 for the train.
Every closed scissor pair and every closed additivity residual
included zero. The visible-minus-closed train penalty was
+9,976…+10,072 Count in plain mode and +9,976…+10,130 in alternate
mode. The signed interaction was −78…+154 Count. Terminal CURRENT
for both closed train modes fell within 53…93 Count.

Selected Mupen passed all 320 guest observations. Selected ares
device objects replayed all 320 visits with the extended host
mailbox deadline. Ares flagged 64 empty visits whose first Cause.IP2
sample was high. Both native stacks preserved the complete command
and surface witnesses. Relative to the physical closed-train
brackets, both were roughly 12,000 Count late for the alternate
mode and for the plain inset-scissor case.

The scope ROM SHA-256 is
`3759b88a3998c9996db8f69296ece4336529d559c0951009b1ee67aad8dc4449`.
The integrated candidate ROM SHA-256 is
`c37412344d966300f08fe647d0192f4d05a3b6f7ab20a87d89ad3acb79784d0a`.
It was built at `abc98a3b` on main `3a1fe7a3` with the pinned
`e356bf3f56f7` SDK and no test exclusions. The archive preserves
the raw cold and native packets, host and device component receipts
and all signed comparisons.

Cold Default and same-boot warm ALL each passed 1,318 rows with no
failures, unexpected skips or verdict changes. All 165 host tests
passed. The controller-selected 94,784-byte raw export and the
deliberately incomplete 424-byte cold mailbox matched their
respective optical copies. The existing FEG1 scope independently
passed all 360 visits on the integrated candidate.

### Serial DMA across the horizontal close aperture

The [DSA1 #1434:56 profile](../rdp.md#serial-dma-across-the-horizontal-close-aperture)
keeps the DSS3 producer and warm observer. It sweeps the close at
half-line 400, uses the same subsequent release at half-line 118 plus
800 Count, and retains a late reset and a reciprocal no-rewrite
control. Its two H_START windows have equal width. The shifted
window moves both edges later by 32. The report keeps the actual
write, order, echo and release brackets.

Both direct NTSC SummerCart64 Expansion Pak cold boots passed all
72 visits. Every one of the 188 decoded signed comparisons on each
boot had a common realized release aperture. The table gives
matched differences from settled closed in CP0 Count across both
boots.

| Nominal close age | Original window IMEM | Original window empty END | Shifted window IMEM | Shifted window empty END |
| ---: | ---: | ---: | ---: | ---: |
| +320 | −64…+64 | −32…+33 | −64…+73 | −32…+32 |
| +384 | +33…+217 | +154…+234 | −64…+62 | −32…+33 |
| +448 | +34…+215 | +151…+234 | +16…+166 | +119…+219 |

The measured +384 write apertures span +386…+420 Count in both
placements. At that age shifting the window changes the matched IMEM
and empty-END contrasts by −218…−35 and −234…−154 Count respectively.
These signs persist in same-RI pairs. The +2420 close remains slow
with or without the next-field rewrite. Pixel-type disable and
restore returns both intervals to the settled-closed bands.
The earlier VHS2 +64 and +800 observations bracket the same broad
transition with a different VI X scale and CPU measurement aperture.

Selected ares with the pinned device objects completed all 72
visits with zero flags and showed no resolved timing change across
the histories. Selected Mupen completed all 72 with valid payloads,
terminal cursors and acknowledgements. It returned `0x80` because
the independent SP and END samples did not bracket the required
milestones. All 72 observed releases from both engines intersected
the corresponding apertures on both consoles.

Scope ROM SHA-256
`8212c3f5ff1af4e2737abec5abc8ee73b96c937dc7e90bf4cbde5df55538c94f`.
Integrated candidate ROM SHA-256
`814ee569985532fd13c099e9df1c872b074e0e605496752c82bff601166644f9`.
The code revision was `f171e0c2` on main `77312755`, built
with libdragon `e356bf3f56f7` and no test exclusions.

Cold Default and same-boot warm ALL each passed 1,318 rows without
failures, unexpected skips or verdict changes. All 165 host tests
passed. The complete 64,872-byte controller-selected trace and
the 1,036-byte incomplete cold mailbox each matched their USB
capture. The existing DSS3 scope independently passed all 64
visits on the integrated candidate.
