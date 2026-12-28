# RDP raster and framebuffer qualification

[Qualification overview](../qualification.md) · [Test documentation](../rdp.md)

## Single-triangle RGBA4 raster controls

The three [single-triangle variants](../rdp.md#single-triangle-raster-controls)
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


## RGBA4 FILL triangle writeback and fetch backpressure

The [five standalone variants](../rdp.md#rgba4-fill-triangle-writeback-and-fetch-backpressure)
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



## Intermediate CURRENT in no-Z shade-and-texture draws

Scoped ROM
`e802ab21eeaefa0e0a78f45d4f4630cc45190a0c17e6b41a938bde2b640f78c9`
completed 224 arms on each of two independent direct SummerCart64
NTSC boots with an Expansion Pak. Both passed the generated
command, texture, framebuffer, Z, interrupt and guard checks.
All 224 corresponding launch brackets intersect across the
physical boots and both pinned native runs. The original #1437
profile also passed all 144 visits in the retained initial-build control.

The early triangle observer requests byte 80 of draw 4. Across
the two boots, CURRENT first reached byte 16 of draw 5 in 62 of
64 visits and byte 88 of draw 4 in the other two. With the
landed cursor matched, narrowing the footprint from 108 to 54
pixels at the same height reduced the observed hold by
483–1,820 Count. That paired result is available in 30 of 32
width comparisons.

At the final texture group, all short lists first reached END.
29 of 32 long-list cuts first reached group offset +24, the
LoadBlock slot in the upload arm. The other three resident cuts
landed at group offset zero or +16. The +24 holds appeared with both
the repeated uploads and the resident NOPs. The matched
upload-minus-resident dwell intervals span −793…+796 Count.
Separate terminal CURRENT upload-minus-resident intervals span
−273…+1,298. Visible-minus-stopped terminal CURRENT spans
+3,568…+27,152 Count. Independent raw MI.DP samples follow the
terminal CURRENT bracket by +1,266…+7,945 Count.

| Stopped VI, footprint | Short terminal CURRENT | Long terminal CURRENT |
| --- | ---: | ---: |
| 108 pixels | 31,998–32,527 | 151,039–152,335 |
| 54 pixels | 21,758–22,030 | 101,885–103,183 |

The table pools the two texture modes at each length and
footprint and reports Count from the actual END write. The
physical intermediate holds reached lower bounds of 3,573 Count.
The packet retains both bounds and the landed command location.

Selected ares `d1a991e3` and Mupen64Plus `6e9df75f` completed
all 224 visits. Ares reproduced the sign of the early footprint
contrast. For long, wide draws with uploads and stopped VI,
its signed crossing residual grows from −1,549…−1,010 Count
at the early triangle cut to −27,408…−26,865 at the final
texture group. Its terminal CURRENT residual is −28,177…−27,377
and its raw MI.DP residual is −28,682…−28,151. Mupen crossed
the intermediate thresholds at different command locations and
recorded no repeated equal CURRENT sample at the early triangle
cut with this polling cadence.

The ROM, ELF, raw wire and native receipts under lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
are archived under
`Accu64Validation/runs/bd1e6d2d02b992f8bc72f799b350d3ff0db15305d006a8996526d89fc8350219/`.
[Scope and decoder](../rdp.md#intermediate-current-in-no-z-shade-and-texture-draws)

## Equal word coverage across different scanline counts

R0E2 ROM
`ebef4fb5d95abbf6267c62981671859885133e6bbaf0cd344be971a724f589d1`
completed all 36 visits on each of two independent cold direct
SummerCart64 NTSC boots with an Expansion Pak. The guest
verified 24 rows and 576 aligned RGBA16 words per draw for
96×24, 48 rows and 576 words for 48×48, and 24 rows and
288 words for 48×24. No partial words were painted. Both
pinned emulators matched these coverage checks and the full
corresponding color and depth hashes. All 36 same-key launch
brackets intersect across both console boots and both emulators.
A separate cold boot completed all 224 original R0E1 visits,
including its short-list contrast.

The table is the signed 48×48 minus 96×24 contrast, in CP0
Count, for the 48-draw resident-TMEM list. Every console
early sample landed at byte +720 in the same draw slot.

| VI | Early CURRENT arrival | Early dwell | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Stopped | +496…+1,040 | −282…+792 | +15,858…+16,655 | +16,119…+16,905 |
| Settled visible | +496…+1,041 | −540…+796 | +15,601…+16,656 | +15,864…+16,901 |

At the same 24-row height, halving the width lowered terminal
CURRENT by 78,061–78,606 Count with VI stopped and by
92,914–94,224 Count with visible VI. The equal-word comparison
keeps the draw count, command footprint, mode, tile contents
and surface base fixed. It changes span count and which
framebuffer rows are touched. The cost persists with VI
stopped, while the single early dwell contrast spans zero.

The locked ares terminal contrast for the taller equal-word
shape was +11,250…+11,790 Count with VI stopped and
+13,296…+13,838 with visible VI. Mupen64Plus's interval spans
zero in both. Its early cut landed at byte +2,000, while
ares matched the console's +720. Both engines completed all
36 visits under
reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
The archive for regular ROM
`fa5d7ce5f6cc536ad126a46feeaf422fa7f4d5bfd4f35a79ca8b5f9485d589d0`
retains the original R0E1 holdout, exact-layout ROMs, raw
wire packets and signed comparisons. The original 576-byte
observer image matches at its installed address.
[Scope and decoder](../rdp.md#equal-word-coverage-across-different-scanline-counts)

## No-Z textured mode crossover at fixed geometry

Two cold direct SummerCart64 boots on an NTSC N64 with Expansion
Pak completed all 72 R0E3 visits with the mode-specific color
checks enabled. Every matched mode pair shares its beam and END
offer apertures. Both modes land at START+720 in all draw-only
visits. The same shape uses identical draw-list, TMEM source
and depth hashes in both modes. The color hashes distinguish
the three expected images per mode. The original R0E2 profile
completed all 36 visits on a separate cold boot of the extended ROM.
Cold Default and warm ALL each passed the 1,086-row suite.

The terminal CURRENT intervals below are signed CP0 Count
differences for the 48-draw list and pool both console boots.

| Comparison | Stopped VI | Settled visible VI |
| --- | ---: | ---: |
| Alternate mode − original, all three shapes | −526…+273 | −784…+528 |
| 48×48 − 96×24, original mode | +15,857…+16,655 | +15,345…+16,654 |
| 48×48 − 96×24, alternate mode | +15,855…+16,398 | +15,600…+16,397 |

With the alternate mode, the 48×48 early draw arrives 497–1,041
Count later than the equal-word 96×24 draw across both VI states.
Its paired dwell contrast spans zero. The corresponding terminal
and raw MI.DP contrasts persist. For the same 96×24 shape,
switching modes has little measured timing effect on the console.
The signed per-arm results retain actual launch and sample
brackets, including the wider visible raw MI.DP variation.

Both pinned emulators pass all 72 functional visits and share
all launch apertures with the consoles. The pinned ares terminal
contrast for visible 96×24 is −74,512…−73,970 Count for the
alternate mode relative to the original. Its equal-word taller
contrast in the alternate mode is +38,386…+38,928 Count under
visible VI. Mupen64Plus reports a near-zero mode contrast,
advances past the early cursor to +2,000, and resolves no
equal-word terminal contrast.

The scoped ROM is
`9d60a59655c09687f4c337f44a0b79ac03733f52abe185308aa6e4a4c9acd228`.
The archive for regular ROM
`439b08e1563f1677032917567f062b9eba7cb38e64d70fd5ec06de4a0f184385`
retains both cold packets, the mode-witness calibration and
the emulator receipts under reference lock
`3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`.
[Scope and decoder](../rdp.md#no-z-textured-mode-crossover-at-fixed-geometry)

## Color-word alignment in resident 0E draws

Both direct SummerCart64 NTSC cold boots with Expansion Pak
completed all 64 R0E5 visits. All 112 pair openings per boot
and all 64 cross-boot launch brackets intersect. The first
cut lands at START+720, the second at +1840 (threshold +1816),
and terminal CURRENT at +4392 in every corresponding visit.
The fixed observer, command and framebuffer bases match R0E4.

These signed intervals compare each translation with zero shift
at the same launch phase, across both boots. Times are in Count.

| Footprint | Shift | Full / partial 64-bit words | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| Aligned | 0 | 576 / 0 | | |
| Aligned | +1 | 552 / 48 | +5,104…+6,157 | +5,622…+6,406 |
| Aligned | +2 | 552 / 48 | +5,104…+6,156 | +5,622…+6,410 |
| Aligned | +4 | 576 / 0 | +3,824…+4,621 | +3,830…+4,870 |
| Tapered | 0 | 351 / 54 | | |
| Tapered | +1 | 351 / 54 | −529…+526 | −265…+520 |
| Tapered | +2 | 378 / 0 | −13,584…−12,787 | −14,086…−13,302 |
| Tapered | +4 | 351 / 54 | −11,536…−10,739 | −12,041…−11,254 |

The aligned one- and two-pixel shifts are another +1,011 to
+1,808 Count at terminal CURRENT relative to the four-pixel
shift. On the taper, shifting two reaches terminal CURRENT
1,776–2,319 Count before shifting four. The same-alignment
control itself moves both endpoints in opposite directions
for the two shapes. Grouping the verified coverage into
aligned eight-pixel blocks changes the aligned 0/+4 count
from 288 to 312 and the tapered count from 223 to 209.
The capture measures geometric coverage and leaves the
underlying transaction size open.

At shifts one and two, the unchanged mode's position-dependent
dither changes the recentered color hash. The per-phase hashes
and all occupied pixels match on both boots. Normalizing the
three X coordinates recovers the original R0E4 hashes for the
24-draw lists. Both reference engines complete all 64 rows
with matching functional witnesses and flag timing `0x100`.
Every signed translated-versus-base terminal and IRQ interval
includes zero on both references. Ares matches the intermediate
landed offsets. Mupen lands at START+2000 in both intermediate
observers. The same-build R0E4 cold holdout keeps its 96 visits.

The exact scoped ROM is
`d3c7fb0ddaf0624993ab1e557c9b63658769ff4f7a93478def055c5c3901a720`.
The validation archive is keyed by regular ROM SHA-256
`a51abf95ff853097194e920f70fe3f447c1f5f92212f2ac655b29791bf45459c`.
It contains the raw captures, per-visit signed intervals,
reference lock `3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`
and handoff revision
`82de502b4b5a77f01e4191bcdc4cbe8b2a5ce73c387f89f8cb63077b30899d07`.

[Scope and decoder](../rdp.md#color-word-alignment-in-resident-0e-draws)

## Framebuffer origin and screen X in resident 0E draws

Two independent NTSC Expansion Pak cold direct boots passed all
64 R0E6 visits each. All 16 within-boot launch quartets and all 64
corresponding cross-boot launches intersect. Color-image origins
are physical `001B6820` and `001B6828`, with a 512-byte pitch. X+4
at the first origin and X+0 at the second paint the same bytes.
The verified first changed addresses of that pair are `001B8048`
for the aligned rectangle and `001B8244` for the taper. Each pair
has identical full-surface and recentered color hashes. The
depth hash, surface guards and IRQ/ACK checks pass throughout.

Signed intervals below use the actual matched launch and read
brackets. Positive Count means the first named arm is later.

| Shape | Contrast | Terminal CURRENT | Raw MI.DP |
| --- | --- | ---: | ---: |
| Rectangle | Screen X only minus baseline | +3,823…+4,625 | +3,831…+4,616 |
| Rectangle | Origin only minus baseline | +3,826…+4,623 | +4,087…+4,616 |
| Rectangle | Screen X only minus origin only | −272…+271 | −520…+265 |
| Rectangle | Both shifts minus baseline | +6,897…+7,698 | +7,158…+7,689 |
| Taper | Screen X only minus baseline | −11,279…−10,737 | −12,039…−11,510 |
| Taper | Origin only minus baseline | −11,281…−10,736 | −12,040…−11,510 |
| Taper | Screen X only minus origin only | −270…+272 | −265…+266 |
| Taper | Both shifts minus baseline | −8,977…−8,431 | −9,480…−8,951 |

The changed destination reproduces the shape-dependent timing
in either encoding. Applying both shifts moves the physical
writes by 16 bytes, restoring each shape's baseline geometric
16-byte group count (288 rectangle, 223 taper) with a different
terminal time. All first CURRENT cuts land at START+720. Second
cuts land at +1840 with one +1816 observation. The separate
terminal CURRENT visits all reach START+4392.

Both locked native references complete all 64 visits with the
same color, depth, physical address and command witnesses.
Their signed screen-only and origin-only terminal and raw MI.DP
intervals span zero. Ares fails the hardware timing order
(`0x100`). Mupen's first sample is already beyond each
intermediate threshold (START+2000), so its pre-threshold
aperture check reports `0x2`. The original R0E5 passes all 64 visits in a separate cold boot.
All 32 origin-zero visits in each R0E6 boot overlap the R0E5
launch and arrival brackets on the same build and both archived
boots, with matching inputs and surface witnesses. The native lock is
`c17c35d4086ef70a9c893aa24337eeb21c0446a7c467d051fa61a08a499fbedd`.

The scoped ROM is
`82438d3cdf8a6c00286db42df17d2480bba8c10de0caa30ec8fc29f3c5203d9f`.
The archive for scored ROM
`e157919ba4dd514c59cfd41627d848a4cf9c2a66585fff6c300e00bb430d8734`
stores the raw captures and exact handoff revision
`9a9fb1ac08633ed58902bddc9401a25c8269a03a6220719d615e3ef69d00692e`.
[Scope and decoder](../rdp.md#framebuffer-origin-and-screen-x-in-resident-0e-draws)

## RGBA16 color origin phase in resident 0E draws

Two cold direct SummerCart64 boots on the NTSC Expansion Pak
console passed 144 R0E7 visits each. All 144 corresponding launch
brackets intersect across boots. The first CURRENT observations
land at START+720. The second observations mostly land at START+1840.
Two observations on the first boot land at +1816 and +1832. Their
raw samples are retained, and comparisons with unequal landing
offsets are excluded from the cumulative intervals. All terminal
CURRENT visits reach START+4392.

These are signed intervals in Count against origin +0, formed
within each reciprocal visit before pooling the two cold boots.

| Origin shift | Rectangle terminal CURRENT | Rectangle raw MI.DP | Taper terminal CURRENT | Taper raw MI.DP |
| ---: | ---: | ---: | ---: | ---: |
| +8 | +4,083…+4,623 | +4,087…+4,617 | −11,279…−10,738 | −12,042…−11,254 |
| +16 | +7,154…+7,697 | +7,159…+7,688 | −8,975…−8,433 | −9,482…−8,696 |
| +24 | +6,386…+6,928 | +6,391…+6,921 | −6,926…−6,384 | −7,691…−6,903 |
| +32 | +7,156…+7,696 | +7,160…+7,690 | −4,369…−3,826 | −4,874…−3,832 |
| +40 | +3,828…+4,370 | +3,575…+4,104 | −8,977…−8,434 | −9,738…−8,696 |
| +48 | +6,644…+7,438 | +6,902…+7,432 | −6,416…−5,872 | −6,922…−6,134 |
| +56 | +9,458…+9,999 | +9,464…+9,994 | −3,856…−3,057 | −4,105…−3,319 |
| +64, holdout | −270…+528 | −265…+265 | −271…+271 | −522…+265 |

All eight reciprocal endpoint intervals at +64 include zero for
each endpoint across shapes and boots. The +32 offset produces a
resolved difference for both shapes. For the +8 shift the rectangle
accumulates another +3,554…+4,639 Count from the first matched
CURRENT cut through terminal CURRENT, and the taper accumulates
−10,525…−9,444 Count. At +56 the rectangle accumulates
+8,419…+9,501 Count in the same comparison. These comparisons
require intersecting beam and END launch brackets across all four
independent visits.

The rectangle at +40 and +56 touches the same total number of aligned
groups at every tested power-of-two size from 8 through 4096 bytes.
The +56 origin arrives +240…+782 Count later at the first matched
CURRENT cut and +5,358…+5,902 Count later at terminal CURRENT.

Both pinned engines pass all 144 functional visits. The signed
terminal and IRQ comparisons all include zero on both emulators.
Ares hits both intermediate apertures and misses the scored timing
order. Mupen is at START+2000 on its first sample and lacks the
required pre-threshold witness at either intermediate cut.

The scope ROM is
`337f5b9ef9fb9e96f17080ef11f20d127ee8dff5647f4404b7403a830bac8d87`.
The archive for scored ROM
`cae14f7919fccfc877948bbd98a0ca7712f2a55b33dda215456ba64dbc40937d`
retains raw console and native packets, per-cut signed comparisons,
physical painted row bounds and their aligned group counts. The
handoff revision is
`658a6e5cd7b771b2e41e669cc80819c474f5e7a175617ab1cd8bec4c32c74bfb`.

[Scope and decoder](../rdp.md#color-origin-phase-in-resident-0e-draws)

### Image-read enable at matched color origins

The `125afe18b206d76cbbed604957e4e3bd68817c918a0c7f1b61d17d8ac00ca344`
scope completed all 128 R0E8 visits on each of two independent cold
NTSC SummerCart64 boots with an Expansion Pak. Both modes retain the
same painted footprint, texture, command and depth witnesses. The
read-disabled palette and full hashes are retained with each result.

The terminal CURRENT intervals below are signed CP0 Count. The
interaction is the origin shift with bit 6 clear minus the origin
shift with bit 6 set, compared within each boot and reciprocal visit.

| Origin pair | IMAGE_READ_EN set | IMAGE_READ_EN clear | Interaction |
| --- | ---: | ---: | ---: |
| Rectangle +0 to +8 | +3,827 to +4,622 | −784 to −240 | −5,405 to −4,069 |
| Taper +0 to +8 | −11,281 to −10,739 | −4,623 to −4,081 | +6,117 to +7,199 |
| Rectangle +40 to +56 | +5,359 to +5,904 | −16 to +527 | −5,920 to −4,833 |

All first-group, terminal and raw MI.DP quartets have common
launch brackets and matching cursor samples where applicable.
Four second-group quartets land at different cursor offsets
and the comparison retains their individual timings. At
terminal CURRENT and raw MI.DP, every +64 interaction spans zero.
Both pinned reference builds complete every functional visit and
their terminal interactions span zero.

The raw packets, source, scope ROM and signed comparisons are in
`Accu64Validation/runs/585cf74bc2026de896d893dca667e46203376726fd9ac08685d05981c74a3c84/`.
The handoff revision SHA-256 is
`80a9cf9b4a7eacd98fa27d4abd47bbe224a7f640764c1d1ee141b400ac0782a7`.

### Pixel-level RGB source control

Two independent NTSC direct SummerCart64 cold boots with an
Expansion Pak completed all 64 R0E9 visits on
`40cb242a1fb303dd716b99dd40e147cd9e7ffbbbdd77f21358645c0ef4d058b1`.
Their ordered RGBA16 grids agree at every sampled pixel.
The physical ColorImage bases are `1B6820` and `1B6828`.
The donor, texture and list bases are `1C5020`, `1B6000`
and `1B3800`. The pitch is 512 bytes.

| Image reads | Physical 64-bit word | RGB source seen in the packed output | Stored coverage high bit |
| --- | --- | --- | ---: |
| Enabled | Either parity | Green tag at that destination | 0 |
| Disabled | Even | Untouched donor-neighbor color at half strength | 1 |
| Disabled | Odd | Rendered red or blue donor lane at half strength | 1 |

In the disabled arms, changing the donor ramp changes 48 of
96 sampled destination pixels per pair and changing its
neighboring words changes the other 48. Recoloring only the
neighboring words moves their output from `49D3/49D5`
to `2B85/2BC5`. Shifting ColorImage by eight bytes moves the
pattern relative to the draw, leaving every overlapping
physical pixel equal. The PipeSync and NOP variants agree.
One earlier pilot visit returned the neighboring family in
both word classes. The raw pilot remains available and the
ROM allows this outcome on a draw while requiring the
alternating signature in its reciprocal controls.

Under lock `3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`,
ares and Mupen64Plus/Angrylion match every donor and read-enabled
destination pixel. Both complete 64 visits with clean
surface, command, cursor and interrupt witnesses. Ares uses
destination RGB for all 3,072 disabled pixels. Angrylion uses
the donor-neighbor family for all 3,072, matching half the
disabled pixels in each visit. Both miss the alternating RGB
grade. The destination shift establishes physical word parity
for these placements. The donor control recolors the words
on both sides, so the capture leaves the exact donor-side
word unresolved.

The original handoff SHA-256 is
`7d71d59ef61650853dc897c4f8e6671bc86c8bb6e39a8074bc58df65b3d456e2`.
The exact ROMs, ELF, ordered pixels and engine receipts are
under `Accu64Validation/runs/42f3b7637eff11bf84fc1aed870aee3149c2407c7fc0c0c8a2844061457f3ae2/`.
[Fixture and decoder](../rdp.md#pixel-level-rgb-source-control)

### Donor word and traversal control

Two independent direct NTSC SummerCart64 cold boots with an
Expansion Pak passed all 64 R0EA visits on scope ROM
`4e99193b85d7a1634b0a74e16ce99bfed1e93f8c72107438803630a1a198cd1a`.
Every donor, untouched tag and destination pixel matched across
the two boots, including the stored high coverage bit.

With image reads disabled and the original donor traversal, all
32 sampled destination draws per boot alternate by physical
64-bit word. All 768 even-word pixels match the four half-strength
lanes of the immediate trailing word at `1C6460`, the final donor
row. The same word supplies all three destination rows. The 768
odd-word pixels match the halved rendered donor ramp. Recoloring
the trailing side changes 48 of 96 pixels in each of eight pairs.
Recoloring the leading side changes zero in each of eight pairs.
The untouched words at the last row are `1C6430`, `1C6438`,
`1C6460` and `1C6468`, in address order.

Reversing the donor's traversal preserves the donor ramp and
coverage. All 32 corresponding destination draws per boot
match that ramp's RGB at full readback strength, with the high
coverage bit set. Every pixel in each orientation pair changes,
and recoloring either side changes zero. The reverse result also
equals half the original CPU seed, so the RGB value alone leaves
the source stage open. With either traversal, the +8-byte target
shift preserves all 72 overlapping physical pixels per pair.

Both pinned references complete all 64 visits and match all
read-enabled pixels, donor pixels, guards and terminal IRQ checks.
Ares produces destination RGB at all 3,072 read-disabled pixels.
Mupen64Plus with Angrylion finds `1C6460` in the forward arms
and repeats its first lane at all 1,536 pixels. It matches
192 forward pixels per boot. In the reverse arms it repeats the
first donor ramp value and matches 384 of 1,536 pixels. Both
references retain the stored high coverage bit throughout and
fail the RGB grade.

The archive includes ordered RGB555, the observed high coverage
bit, absolute donor halfword addresses, and the frequencies of
alternating, neighbor-only and donor-readback patterns. The earlier
R0E9 halo pilot records its one all-neighbor visit. The R0EA pilots
identified a reverse-traversal color class and the final-row source
before both were scored on the final build.
The original R0E9 selector passes all 64 visits on the same integrated
build, reproducing both archived ordered pixel grids.

The archive is
`Accu64Validation/runs/6ab107821ae33f759774aa6bbcd12313ecc195dc054b527485e738c259cb88bd/`.
The rechecked handoff SHA-256 is
`f848d6df1b9d0393e370c6f4ce613050e7b5072cb7b347e3286033bd7dc9b1eb`.
[Fixture and decoder](../rdp.md#donor-word-and-traversal-control)

### Mapped FIFO fifth and sixth bursts

Two independent direct SummerCart64 cold boots on the NTSC N64 completed
108/108 RFB1 visits each. The scoped ROM SHA-256 is
`c453aacba5073921eaf3e13c92e943aa12563b2199df346b0ab9f0633489f7d7`.
START is `0x1b3800`, the color image is `0x1b6820` and the depth image
is `0x1c5020`. Each draw cursor agreed between boots and reciprocal orders.
Five inert-list cursors differed between boots on intersecting apertures.

These are the byte offsets observed at the nominal Count cuts. The
packets retain the actual Count brackets around every read and the END write.

| Leading NOPs | +96 | +104 | +112 | +120 | +128 | +136 | +144 | +152 | +160 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 6 | 320 | 320 | 320 | 376 | 400 | 400 | 456 | 480 | 480 |
| 8 | 376 | 400 | 400 | 424 | 480 | 480 | 480 | 480 | 480 |
| 9 | 320 | 360 | 400 | 400 | 400 | 480 | 480 | 480 | 480 |

The six-NOP arm brackets passage of +328 at +111–132 Count and reaches
+456 before +480. The eight-NOP arm is already past +328 at the first
cut and brackets +408 and +480 separately. The nine-NOP arm crosses
both sixth-burst thresholds within the same observed bracket. The
packets retain the per-visit brackets and the cursor observed at each
threshold crossing. MI.DP was clear in every early tuple.
Terminal CURRENT, interrupt, ACK and hashes agreed.

The pinned ares and Mupen64Plus stacks each completed all 108 functional
visits. Ares reported +480 in every draw cut, ahead on 32 of 54 matched
draw visits by up to 160 bytes. Mupen reported +1008, +1024 and +1032
for the six-, eight- and nine-NOP draws, and was 528–712 bytes ahead.
The hardware archive is indexed by the scoped ROM SHA-256 above and
includes all raw packets, receipts and per-visit signed comparisons.

### Crossed START and leading NOPs in the mapped FIFO

Two direct SummerCart64 cold boots on the NTSC N64 with Expansion
Pak passed all 84 RFB2 visits. The scope ROM SHA-256 is
`45d721f35eaa0dd6f8bdd9ffb9094cad1f1291d3ebd4401450c73ce9598f9e3a`.
START values `1b3900` and `1b3910` cross six and eight leading NOPs
and share one inert list per START. The early START with eight NOPs
and the late START with six both place opcode 0F at `1b3940`.

All 28 same-triangle draw comparisons intersect their Count brackets.
The table pools the signed CURRENT offset of the early START with
eight NOPs minus the late START with six. Each row covers both visit
orders on both boots.

| Nominal cut in Count | Signed CURRENT bytes | With inert START contrast subtracted |
| ---: | ---: | ---: |
| +96 | +56…+136 | −72…+136 |
| +104 | +80 | +80 |
| +112 | +80 | +80 |
| +120 | +40…+56 | +40…+56 |
| +128 | +80 | +80…+200 |
| +136 | +80 | +80 |
| +144 | −56…+24 | −112…+24 |

At the common triangle address, eight NOPs reach START+328 by
+109…+110 Count. Six NOPs are still below it at the negative cuts
whose lower bounds are +111 Count. At START+408 the eight-NOP arm
is observed by +133 and the six-NOP arm has a last-below lower
bound of +136 in both boot-B orders and the forward visit on boot A.
The boot-A reciprocal eight-NOP visits have some later cuts below
an earlier reached threshold. START+480 is observed with eight
NOPs, and every sampled six-NOP cursor remains below it through the
last cut. The archive keeps these separate one-sided and inconsistent
bounds.

Shifting START by 16 bytes with the lead fixed gives zero cursor
delta at +104 and +112 in all matched visits, for either lead count.
Other cuts show placement variation. Across boots, 49/56 draws and
25/28 inert comparisons have identical cursors at intersecting
apertures. MI.DP stays clear in every early tuple. All final image,
command, guard and ACK checks pass. The same-build RFB1 holds its
108-visit guest score. Against each earlier RFB1 boot it reproduces
52 of 54 aperture-matched draw cursors and reads 80 bytes less
on the other two.

Both pinned engines finish all 84 visits. Across 56 matched draw
cuts per boot, ares matches 10 and 11 and Mupen matches zero.
The archive, indexed by integrated ROM SHA-256
`bb3f29559f8725eb807d38bf03d4c9a5bbbba1787953a532a105a35c6ecaf5dc`,
includes exact native versions and every signed comparison.

### First-span launch and second-row entry

Two independent direct SummerCart64 NTSC Expansion Pak boots passed
176/176 RFS1 visits. The exact scoped ROM is
`556dc467d8615fad8cfefa57b43028f215d0beb41eae8d45a3671849ffa1c20c`.
The aligned command base is `1b3800` and the fixed cached observer
at `801a8000` is byte-identical to RFC1. The wide draw's command,
color and depth hashes also match RFC1. There are 84 matched
width pairs per boot at intersecting END-relative read apertures.

| Covered width | First-row entry | First-row middle | First-row far | Second-row entry |
| ---: | ---: | ---: | ---: | ---: |
| 192 | 177–235 | 448–504 | 768–865 | 832–898 |
| 96 | 177–225 | 320–416 | 448–536 | 512–575 |

The table encloses each visit's last-clear and first-painted brackets
in Count from the single END. The signed wide-minus-narrow brackets
span −48…+58 Count at entry, +34…+184 at the middle, +264…+415
at the far tap, and +257…+386 at entry to row two. In both orders
on both boots the far pixel was painted while row two's entry
remained clear. The common apertures were +833…+865 Count for
the 192-pixel draw and +512…+541 for the 96-pixel draw.

Separate terminal CURRENT and raw MI.DP brackets span
61,375–61,515 and 61,054–61,190 Count for 192 pixels, and
32,317–32,398 and 32,189–32,263 for 96 pixels. The packet retains
both event observers, raw status and ACK, and every seed and
settled color word. Both engines preserve the final image hashes.
Pinned ares matches 75/168 and 72/168 phase-matched pixel states
on the two boots. Mupen matches 93/168 and 96/168. Both miss the
guest publication controls. The signed comparisons and exact
native component pins are in the archive named by integrated ROM
SHA-256 `b28f2e547b61f8209389f309153237d2ad199382116bf0e6643fa4c291b1a440`.

### Mapped FIFO credit and first-row color

Two independent direct SummerCart64 NTSC cold boots with an Expansion
Pak passed all 680 RFC1 visits per boot. The scoped ROM SHA-256 is
`7f9c64b87996afce4776a3ed5cec99a2bff064af50a9342d516960f81ff1c484`.
The physical list starts are `0x1b3800` and `0x1b3e48`, with the
shifted boundary at `0x1b4000`. Both use color `0x1b6820`,
depth `0x1c5020`, texture `0x1b6000`, and the byte-identical
RDS1 CPU observer at cached `0x801a8000`.

| Draw | Leading NOPs | Aligned CURRENT | Shifted CURRENT |
| --- | --- | ---: | ---: |
| Large 0E | 0, 5–7 | +400 | +400 for 5–7 |
| Large 0E | 8–10 | +480 | +440 for 8 |
| Large 0F | 0, 5 | +400 | +400 for 5 |
| Large 0F | 6–10 | +480 | +440 for 6–8 |

The table gives bytes from START at the independent +176 and +208
Count cuts, with actual CURRENT apertures of +176…192 and +206…223
Count. PIPE_BUSY is set, the intended END is accepted and raw MI.DP
is clear. The 0F entry pixel remains clear at the matched
+176 apertures. With 6 or 7 NOPs, the aligned 0F passes through
START+456 at the +144 cut (actual +143…159 Count) and reaches
START+480 by +176. Changing
the page placement limits the same early advance to START+440.
The stable onset is six NOPs for 0F and eight for 0E. All inert
controls retain the corresponding command count and signed cursor
witnesses. Actual Count bounds and individual cuts are in the packet.

A later direct SC64 boot of the RSC1 integration returned
START+472 in the aligned ten-NOP Z arm, at a +176…190 Count
aperture. The +208 cut and both reciprocal cuts returned +480.
The score retains both observed early states for that cell.
The independent +208 cut keeps the exact +480 requirement.
The original packet and both reciprocal cuts are in the
RSC1 archive.

The 0F first-row witnesses use uncached halfword addresses at physical
`0x1b8044` and `0x1b81bc`. The entry pixel is already `0xfcc1`
at the first +256 Count cut. The far pixel retains `0x2a53`
through the +640 cut and reaches `0xfcc1` at the +896 cut.
The matched +640 aperture is +640…664 Count on both boots,
and the paired +896 apertures fall within +897…919 Count. The
archive retains the independent read brackets and the words.

Both pinned engines complete all 680 visits with the final surface
and interrupt guards. Ares reproduces the stabilized thresholds and
the shifted frontier. At the matched aligned +144 cuts it is +24 bytes ahead of hardware
for 0F with 6 or 7 NOPs (+480 against +456). Both 0F first-row pixels
on ares are still clear at the +896 cut. Mupen misses the frontier
and first-row checks, with both pixels already painted at the
+256 cut. The archive retains the component hashes under lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`.

| Packet | SHA-256 |
| --- | --- |
| SC64 A | `12e2a126663fe545abef68d33485bf00927b6d0ceab550f733f388785a03c8d9` |
| SC64 B | `5321b0da75f3326b6510e7dfe0a18ee51e7fc31bd46aa68b8166d3452a18232e` |
| ares | `8925af74c5e91a03414a607166631d0630674739cac82d2a438daf88939a5290` |
| Mupen | `d3c4390467fec4d9a778679921c454a60c5b0730e51586542d3b41e9ab6a0972` |
| RDS1 same-build SC64 holdout | `ecfd2c560bf5b70351962b7b198b2dff399f6beb8a8d33f4f92a1b781d7692d2` |

The same-build RDS1 selector passed all 694 visits on a separate
direct cold boot.

The integrated validation archive is keyed by
`e10ceeff2195882b4c2d1e4a0e5054fccaaaec41e616f40ffa6b2d19975eb79e`.
It retains handoff revision
`5bf2e94f6dd198968e09160c9ff22da0527de612575f188232d5c0d76c872b7f`.
[Scope and decoder](../rdp.md#mapped-fifo-credit-and-first-row-color)


### Staggered CPU and RSP mapped-fetch observations

The [RSC1 scope](../rdp.md#staggered-cpu-and-rsp-reads-of-one-mapped-range)
passes all 48 visits on each of two independent direct SummerCart64
NTSC cold boots with Expansion Pak. The scoped ROM SHA-256 is
`c1bad8fd3e2af73591c23e78dad9fb0f94078dcf79b8107b55310e2cd19d0084`.
The list occupies `0x1b3800–0x1b5800` and scanout begins at
`0x1d3800`. Actual END offer brackets fall at +147…149 Count
from the sampled edge of halfline 192.

Both boots verify all 128 CPU-first and 128 RSP-first slots.
Each boot has 140 confirmed slots with nonterminal CPU CURRENT.
All 256 CPU apertures per comparison intersect on each boot.
The combined arithmetic-minus-halted cursor range is −160…+160
bytes. CURRENT-observer minus arithmetic spans −160…+160 bytes.
Every paired terminal and raw MI.DP interval contains zero.
These are signed local differences from sparse polling. The
capture retains the individual apertures and page crossings.

The prior Mupen clock trial, replayed with the same component
manifest and launch options on both sides, completes all 48
visits per mode. With the legacy clock the running arithmetic
sham is 510–1,283 Count earlier than halted for both terminal
CURRENT and raw MI.DP. With the shared clock every corresponding
interval contains zero. The shared clock still reaches terminal
CURRENT strictly before hardware in four of sixteen CURRENT
observer visits per boot, and raw MI.DP early in all sixteen.
Pinned ares completes 48 visits. Selected Mupen completes
the packet but fails the running-arm guards, including 176 missing
tagged samples in the CURRENT-observer visits. All CPU observations
and the partial RSP records are retained under the pinned lock
`91dab745a178c7045911fc22837d7bf557de6003d7631707c8bcc23b51339b4e`.

| Capture | Packet SHA-256 |
| --- | --- |
| SC64 A | `3ec4f3442ada8d4caccf743fc12865fd9a7eb6cf022353190fc355ed97c52b85` |
| SC64 B | `5c7a487cff2207b108fc5c6d9822ff10e46eaf8cdd7012a2c72b582091492085` |
| Mupen clock trial legacy | `347c8eec132235d593dbe49d306a7f93d614af4762039298068e22927cb4fc1c` |
| Mupen clock trial shared | `43b171671b1ff842b82a19453ffc32b1461c11134fe5fd97f9ebf3fdd17bd5e5` |

The integrated validation archive is keyed by
`aad49862072737522f4c78de056c791a609b74868567d7d6233734e91f45bd8e`.
The paired RSC1 comparison build is
`873417019827f02d342e2b6213c4e779a20494abffb3f69d7f9a1f5ef11d861a`.
The final integration adds only the RFC1 calibration to that build.
Both RSC1 instruction images remain byte-identical at their fixed
execution addresses.


### First scanout pause with parked SP

RFB2 passed 216 visits on each of two direct cold NTSC SummerCart64
boots. The original RFB1 selector passed 160 visits on another cold
boot of the same linked build. The 704-byte position-independent
observer image matches the RFB1 ELF byte for byte. The installed
CURRENT load is `801A81E0` in all arms. The four runtime immediates
select the preceding beam line, target beam line, END deadline
and first read deadline.

The realized END brackets span +267…287 Count from the sampled
beam edge. The first read spans +45…63, +60…79 and +172…192
Count from END in the three respective cut groups.

| First CURRENT target | Halfline 192, visible minus closed | Halfline 194, visible minus closed |
| --- | ---: | ---: |
| +48 Count | 0 bytes in 32 pairs | 0 bytes in 31 pairs |
| +64 Count | 0…+8 bytes in 32 pairs | −8…0 bytes in 30 pairs |
| +176 Count | −144…−24 bytes in 32 pairs | −144…0 bytes in 31 pairs |

Pairs intersect at the actual END offer and CURRENT read on both
the beam and offer-relative Count axes. The +48 read also agrees
between the two programmed halflines in each matched open or
closed pair. The raw RI words in the paired open/closed visits
differ only at bit `0x10000`, and the visits reverse the ordering.
At +176 the visible cursor is behind in 61 of 63 pairs. The packet
retains separate terminal CURRENT and raw MI.DP brackets.

Both selected emulators and the exact relinked periodic and flat
ares trials pass all 216 functional visits. Across the two cold
boots, the flat trial matches all 62 visible +48 reads in common
hardware, periodic and flat apertures. The periodic trial matches
42 of 62. With both window states matched across hardware and
native, the flat trial still predicts a 48–80 byte deficit at
+48 and the periodic trial predicts 48–152 bytes. Hardware
measures zero. The absolute flat match accompanies a lead in
its closed-window arm. The later +176 deficit establishes
visible contention. The observed windows leave the order of
the first grant and cursor publication unresolved.

| Input | SHA-256 |
| --- | --- |
| Scoped RFB2 ROM | `8fb4807df0bd446e2eb86ff83106535225150f4532b4ac04f0c25e28c56c0075` |
| SC64 A | `fbe6918459c02eb72e8a12b93ed0a6a7a63f830cb8cfb46a2cbd523de2257693` |
| SC64 B | `9e63dad46fbe708d4f74f6da1a61d218b504bc5f88658ef2ea9463cb6b7f64d0` |
| RFB1 control packet | `dc73888bb657c93c362105e6100e965c30f1e0e042147cb2fd4b3cc85c5ac52a` |
| Request revision | `ae702da1b79f5110a0503ad79359c5e384e96dd98954250145f10521652dfe78` |

The qualification archive is
`Accu64Validation/runs/a36446582a2f1879bbb1476c1ae2e0a043807a6dd0b787784818d5a3bca88f1c`.
It contains the earlier exact ROM, its separate cold packets,
all pinned emulator receipts and the signed comparison.

### Long mapped fetch with open and closed scanout

RFB1 completed all 160 visits on each of two direct SummerCart64
cold boots of an NTSC N64 with an Expansion Pak, neutral replies
on four ports and an isolated EEPROM seed. The paired selector has
SHA-256 `3d6281ac69f6827f063f1d799db02503d6658e848d6cc40453b4d104fdf97bc9`.
The integrated ROM has SHA-256
`1db23c1864574566dfd48b54e4bde2081e78d9d87d246acfefc1d1d7b44e450e`
and uses libdragon `e356bf3f56f7`. The installed observer is at
`801A8000` with its CURRENT load at `801A81E0`. The command
image and hash match RSC1.

The measured END openings were +147…149 and +275…277 Count from
the sampled halfline-192 edge. All 80 open/closed offer pairs and
all 1,280 corresponding cursor intervals per boot intersected.
The early pairs include a repeated scanout-dependent gap:

| Nominal END age | Previous equal cut | First sustained gap | Shared Count aperture from END | Visible / closed bytes |
| --- | --- | --- | --- | --- |
| +144 | +240 | +256 | +254…269 | 960 / 1,032…1,040 |
| +272 | +128 | +144 | +144…156 | 480 / 560 |

The first gap samples bracket +403…449 and +419…464 Count,
respectively, from the measured beam edge. Moving END by 128
Count moves the nominal gap cut by 112 Count in the opposite
direction, while those beam apertures intersect. Across all
matched nonterminal visits, the visible cursor difference
reaches −1,624 bytes. Thirty-seven nonterminal cuts per boot
agree exactly across open and closed scanout.

The signed visible-minus-closed brackets from compatible
interleaved phase sweeps are in Count:

| Observed threshold | +144 launch | +272 launch |
| --- | ---: | ---: |
| 2 KiB CURRENT | +48…108 | +66…126 |
| 4 KiB CURRENT | +176…240 | +162…220 |
| 6 KiB CURRENT | +272…334 | unresolved |
| Terminal CURRENT | +353…413 | +368…431 |
| Raw MI.DP | +362…407 | +375…426 |

Inconsistent cross-visit intersections remain open. At the
shifted launch, two of four 4 KiB, one of four terminal and two
of four raw MI.DP combinations yield compatible intervals.
The independent per-visit bounds give strictly later terminal
CURRENT in 49 and 47 of 80 pairs and strictly later raw MI.DP
in 52 and 51 of 80 pairs on the two boots. The remaining
intervals include zero.

Ares and Mupen64Plus each pass all 160 functional visits under
reference lock
`1763aed05512d4858b33628266a89904aed678802e632e3bb71f91a371c39f06`.
Their matched open/closed cursor deltas stay within 32 bytes and
their paired terminal and IRQ intervals all include zero. The
closed-only comparisons retain the absolute residual separately.
The original RSC1 capture and the 48-visit holdout retain the
separate CPU/RSP observer test.

The qualification archive is keyed by the integrated ROM SHA-256.
The handoff was checked again before qualification at SHA-256
`190e8d1dcc639b8e028afcc0bff1848d7f57364d89f1e1123c3b7fdfc63e30f4`.
[Fixture and decoder](../rdp.md#long-mapped-fetch-with-open-and-closed-scanout)

### Mapped triangle and command frontier

Two independent direct NTSC SummerCart64 cold boots with an Expansion
Pak passed all 694 RDS1 visits on selector ROM
`b3d7ce23a906f0f40df88cd6f6188aeb8869f83161fee7c42feea5067d42242`.
The list is at `1B3800`. Its initial split END is `1B40B0`
and its final END is `1B48B8`. VI and H_START read back zero,
with an empty vertical window, halted SP, idle AI and quiet PI/SI.
All repeated command hashes and completed surface witnesses agree
within each shape.

Each interval below pools two visits on each console boot. The
terminal CURRENT and raw MI.DP intervals come from different visits
with the same initial END. Count is relative to the initial offer.

| Prefix | Minimum observed hold at START+400 | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: |
| 22 NOPs | — | 1,022–1,164 | 1,085–1,159 |
| 16×4 0E | 112–117 | 1,214–1,293 | 1,215–1,287 |
| 192×88 0E | 26,481–26,485 | 27,773–27,852 | 27,711–27,846 |
| 16×4 0F with Z | 242–245 | 1,341–1,483 | 1,405–1,542 |
| 192×88 0F with Z | 59,761–59,764 | 61,309–61,452 | 61,053–61,191 |

The +400 frontier includes 224 bytes past the 176-byte prefix.
The large-0E cursor advances from +400 within 26,623–26,894 Count.
The last-row color changes within the separate 26,112–26,649
aperture. The large-0F cursor advances within 59,903–60,173, with
last-row color appearing within 59,392–59,933. In all four visits
per shape the first positive color cut shares its nominal deadline
with a separate sample still at +400. The apertures overlap, leaving
the exact order within that window unresolved.

The early END-only write occurs at 766–769 Count. The final END
reads back within 174 Count of that write while CURRENT is still
+400, PIPE_BUSY is set and MI.DP is clear. Before the late write,
the +28,160 cut gives the original split END and CURRENT at +2,224,
with the last-row color present in a separate visit. The late
write occurs at 28,671–28,674 Count and the new END reads back within
172 Count. The NOP-only splits retain their separate acceptances.

The large depth draw has signed raw-DP-minus-terminal intervals
of −399…−118 Count from the independent polling visits. The
coarser tuple cuts see both conditions change between the same
two apertures. The signed comparison retains the difference between observer
visits. Sub-aperture ordering remains unresolved.

Both pinned reference engines pass all 694 functional rows and
fail the frontier check. Selected ares holds the initial +400
cursor and accepts the early END. It reaches the large 0E and 0F
terminal cursors at 25,725–25,803 and 41,085–41,164 Count.
Its last-row color in the late split remains clear at +28,160.
Selected Mupen reaches terminal CURRENT for both large single-END
arms at 959–1,025 Count with the last-row color already visible
at +128. The archive retains the signed matched cursor and
completion comparisons.

The scored ROM and readback are archived under
`Accu64Validation/runs/7fda00f91f02533d1697bd9c928b6bb3894ef607d0d2650e9eb4ba829e9fd30e/`.
The rechecked handoff SHA-256 is
`5602f074a75d566c5f57439fe6a041d87178f7174dfc1a43c1f3faa531f22b2f`.
[Fixture and decoder](../rdp.md#mapped-triangle-and-command-frontier).

## Offered length for aligned and tapered 0E draws

R0E4 completed all 96 visits on each of two direct SummerCart64
NTSC cold boots with an Expansion Pak. All corresponding
beam and END launch brackets intersect. Each length uses
the expected color hash for its shape and the same common
command prefix, with depth untouched and fresh DP interrupts
acknowledged. The 576-byte observer matches the R0E3
image at its fixed installed address `801A8000`. The list,
color, depth, texture and scanout physical addresses are
`1B3800`, `1B6820`, `1C5020`, `1B6000` and `1D3800`.

The first draw-only observer lands at START+720 in all 48
physical visits. The second uses START+1816 as its threshold
and lands at +1840 in 46 of 48 visits, +1832 once and +1816
once. All length contrasts at both cuts include zero, including
the four second-cut comparisons with different landed cursors.

These signed intervals pool the two physical boots and
report the 48-draw minus 12-draw contrast from the END offer.

| Footprint | VI | Terminal CURRENT | Raw MI.DP |
| --- | --- | ---: | ---: |
| Aligned 96×24 | Stopped | +136,689…+137,231 | +133,113…+133,642 |
| Aligned 96×24 | Visible | +160,752…+161,554 | +155,642…+156,682 |
| Tapered 108×27 nominal | Stopped | +118,770…+119,310 | +115,190…+115,720 |
| Tapered 108×27 nominal | Visible | +139,505…+140,046 | +135,672…+136,713 |

The 24-draw arm lets the 24→48 increment be compared with
twice the 12→24 increment at the same measured launch phase.
The signed difference spans −10,277…−5,332 Count at terminal
CURRENT across all matched trios. At raw MI.DP, 15 of 16
trio intervals include zero. The other is an aligned visible
visit. The pooled raw MI.DP range is −1,311…+1,816 Count.

Both reference engines passed all 96 functional visits under
lock `3d012faaea53147ef2b9ed3cf95df9e579f2b21dfeb4b6eadc71a3a43a3b2f11`,
and all native-to-console launch brackets intersect. At the
taper's matched landed cuts, ares is 1,011–1,810 Count early
in the first group and 4,338–5,901 early in the second. Its
tapered terminal residual grows from −7,184…−5,362 Count at
12 draws to −16,141…−12,786 at 24 and −32,271…−26,864 at 48.
Its 48-draw aligned terminal residual is +2,546…+3,856 Count.
Selected Mupen lands at START+2,000 in both intermediate
observers and remains 149k–203k Count early at 48-draw
terminal CURRENT.

The scoped ROM is
`219a650752d474706450a9c5890fd8b568e82f6c4cb22345bcdd395a267b19d1`.
The archive for regular ROM
`fac9f7a83bfe43be43696ca1fccc97d41abdc51992b76f2df3ae657dec30b274`
retains the exact ROMs, build identities, raw packets and
signed per-phase comparisons. Separate cold runs of the
corrected ROM passed all 224 R0E1, 36 R0E2 and 72 R0E3
visits. [Integrated verification](landing.md#offered-length-for-aligned-and-tapered-0e-draws)
[Scope and decoder](../rdp.md#offered-length-for-aligned-and-tapered-0e-draws)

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

[Fixture and decoder](../rdp.md#vi-scanout-across-a-pending-rdp-wrap).
The validation archive under the ROM hash includes the raw SC64 and
native packets, per-visit beam, write and event brackets, adjacent
version 1 compatibility evidence, and native component pins.

The full default startup comparison used `55a1c81` and `b2ab426`
on independent cold boots with identical hardware setup. All 872
outcomes match by ID. Both transcripts have 373 exact matches, 145
timings in range, 284 observations, 69 documented skips and one
expected BREAK.

### Absolute blank terminal timing

The version 2 packets already contain the first END write and
terminal CURRENT brackets. With `--check-blank-terminal`, each cold
packet passes all twelve absolute and paired width checks against
the other cold packet. All four reciprocal visits per workload
match the measured offer apertures and the command, texture and
surface witnesses. The comparison retains the slower half-width
wrap visits in the physical reference band.

The detached common covered-word trial under ares lock `6515ba67`
also matches the witnesses and offer apertures. Its raw packet is
`c7d6dcb7ca018ad1320c4a5981957fbe419cda4e1350a0d355dadb8314883376`. These are blank
first-END-to-terminal brackets for the wrapped arms, in Count.
Signed intervals subtract the physical band from the trial's
median bracket.

| Workload | SC64 cold reference band | Trial median bracket | Signed residual |
| --- | ---: | ---: | ---: |
| Wide `0E` | 148,218–148,804 | 148,219–148,550 | −585…+332 |
| Half-width `0E` | 99,323–106,313 | 86,012–86,342 | −20,301…−12,981 |
| Wide `0F`, Z disabled | 148,218–148,807 | 148,219–148,549 | −588…+331 |
| Half-width `0F`, Z disabled | 99,322–107,329 | 86,012–86,340 | −21,317…−12,982 |

The trial misses the four half-width checks and four paired
width contrasts across the two layouts. The raw DP and
visible-minus-blank comparisons remain separate. Both widths use
the same 27- and 29-row extents, so the paired contrast measures
the width dependence at those row counts.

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
[Fixture and decoder](../rdp.md#i4-fillrect-and-vertical-scissor-bounds)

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
[Fixture and decoder](../rdp.md#horizontal-clipping-and-one-covered-row)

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
[Fixture and decoder](../rdp.md#two-covered-rows)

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

[Fixture and decoder](../rdp.md#opaque-rgba16-width-and-end-cadence)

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
[Fixture and decoder](../rdp.md#framebuffer-word-alignment-companion)

## Force-only blender memory RGB map

Two independent cold NTSC N64 boots with an Expansion Pak and
SummerCart64 direct boot ran standalone ROM
`f1e3eceae822e064dc5e36dbc4978757095b3c4cdcde11140f3febc8e2be8519`
with libdragon `e356bf3f56f7`. Each completed 256 trials.
The three image guards, predecessor witnesses, terminal CURRENT
and IRQ acknowledgments passed. The stored high coverage bit
was set at every covered probe pixel.
[Fixture and decoder](../rdp.md#standalone-rgb-carry-map)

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
[Fixture](../rdp.md#shade-only-framebuffer-read-and-force-blend-timing)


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
[Fixture and decoder](../memory.md#short-spacing-third-row-refill)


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
[Fixture and decoder](../memory.md#final-uncached-row-touch)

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
[Fixture](../rdp.md#cpu-work-at-paced-end-deadlines)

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

## Foreground Z rejection timing score

The #1141 timing extension passed both cold batches and their
targeted selections, with 56 total draw and NOP trials. Surface,
guard and ACK checks passed. The guest score separates the two
signed reject-minus-pass intervals from the absolute raw DP
time and retains the existing signed machine-readable records.
[Fixture](../rdp.md#opaque-triangle-opcodes-and-foreground-z)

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

## Shade-only blend at a second width

### Explicit memory-color inputs

ROM `ebfe6e89ae411134d532b82fba84b873ed11892cc337bf91094e6469572257b8`
ran on the original NTSC N64 with Expansion Pak, direct SummerCart64
launch, four neutral controllers and libdragon `e356bf3f56f7`. #1152
passed all 48 visits across cold startup, three targeted runs, warm
`ALL` and `SHUFFLE 1`. Targeted #1147 and #1161 also matched.

Each of the six red force-only visits read back `7B818381` from the
scratch image and produced upper word `83817B81`. Each of the six blue
visits read back `039F03A1` and produced upper word `03A1039F`.
The recorded lower words were `45414541` and `05510551`, with surface
hashes `F013DE25` and `2A3502F5`. The ROM scores the seed readback
and upper word for force-only blending, and retains both the lower
word and the hash in the report.

| Image read | Terminal CURRENT from final END | Raw DP from final END |
| --- | ---: | ---: |
| Off | 9,830–10,048 Count | 20,534–20,801 Count |
| On | 29,092–29,508 Count | 51,280–51,823 Count |

All 1,068 cold and warm verdicts matched the framebuffer qualification.
The shuffled run recorded one no-response packet from the second
controller in #558. The full transcript and #1152 verification are
archived under the seeded ROM's SHA-256.

### Original unseeded qualification

ID 1152 passed all 32 trials on two independent cold NTSC N64
boots and their targeted USB reruns. The qualified ROM SHA-256 is
`3cc79d7b3687bcce0d7d741fb9c5fdd17cb59ef3b8731e10089993726d451d35`. The console used
libdragon `e356bf3f56f7`, Expansion Pak, EverDrive-64 X7 and four
neutral controllers. One earlier cold calibration and USB rerun
recorded 16 trials before selecting the new width's timing and
color oracles. The same image's #1147 recorded 20 wide trials
across the two scored cold batches.
[Fixture](../rdp.md#96-pixel-covered-holdout)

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
[Fixture](../rdp.md#shade-only-framebuffer-read-and-force-blend-timing)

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

## Penultimate 0D padding placement

ID 1143 passed two cold NTSC N64 boots and their targeted
`RUN 1143` reruns using an Expansion Pak, EverDrive-64 X7 and
four neutral controllers. All four sweeps matched all 36 trials.
Both 717-row cold batches preserved all 716 earlier outcomes,
including #1135, #1136 and #1137. OBS was unavailable. The raw
USB captures include all timing and state witnesses.
[Fixture](../rdp.md#penultimate-0d-padding-placement)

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
[Fixture and controls](../rdp.md#opaque-triangle-opcodes-and-foreground-z)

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
[Fixture](../rdp.md#compare-only-z-blending-and-rdp-fetch-backpressure)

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
[Fixture](../rdp.md#triangle-color-visibility-before-fullsync)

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
[Fixture](../rdp.md#rdram-device-placement-holdouts)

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
[Fixture](../rdp.md#rdram-placement-isolation)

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
captured. [Fixture](../rdp.md#framebuffer-reads-and-z-traffic)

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
[Fixture](../rdp.md#repeated-opaque-triangles)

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
in the earlier [tagged holdout](rdp-texture.md#tagged-tmem-copy16-holdout).
[Fixture](../rdp.md#copy16-opcode-0d-decoder-controls)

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
[Fixture](../rdp.md#rgba32-copy-triangle-coverage)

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
[Fixture](../rdp.md#copy16-opcode-0d-and-edge-step)

- Original exact ROM USB wire SHA-256 `7e3346cede66692f473d3fc7ebde48ece144613945f5d03ca60c4f83669f09cd`.
- Independent exact-ROM replay USB wire SHA-256 `12ff680887cf4fb8f5d0b37594adadd9ead6381e8355e50046ff93c39fbf1f53`.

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
[Standalone schedule](../rdp.md#copy16-opcode-0d-and-edge-step)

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
[Standalone schedule and byte masks](../rdp.md#standalone-copy32-rectangle-and-fresh-start)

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

## COPY rectangle footprint and packing

Four SummerCart64 direct cold boots used the same NTSC N64 with
Expansion Pak and stopped scanout. Each profile passed all 64
visits per boot, including both reciprocal orders, the pixel and
neighbor guards, and the fresh START, drain and raw MI.DP checks.

| Format | Cold mailbox ROM SHA-256 | Copy submission to raw MI.DP, Count |
| --- | --- | ---: |
| COPY32 | `ef4f6dd965d4364365de5f212b845a87df18aa5e79230aeecc92ae6b720bdd04` | 322–379 |
| COPY16 | `acaa126b899702c7146a2892e1cff6ba3ce40c5eae57fdd759ebb159af0d98d7` | 332–391 |

The COPY32 masks and the patterned `42C6A55A` word at X=3 agree
across boots. The boots differ at 25 other copied word samples,
with the same differences still present after the fresh range.
All COPY16 word samples are identical between boots. In the
patterned X=2 eight-pixel arm COPY16 returns `F80107C1 003FFFFF
4211C631 A5295AD7` in order. COPY32 preserves the remaining raw
packed words for comparison.

The prior-main ROM `a4baae84` and the first integrated profile ROM
`3f8168d6` reproduce the same legacy #307/#308 word-only failures
after cold Default and warm ALL on direct SummerCart64. Both read
`0000ABC5 AE0FA059` at the two aligned positions and
`0000A29D 42C6A55A 00000000 0000A059` at the four shifted positions.
Their masks, guards, marker, cursor and IRQ witnesses agree. The
legacy score now requires these masks and the stable patterned word.
The older X7 observations remain above as separate captures.

[Profile selectors, masks and decoder](../rdp.md#copy-rectangle-footprint-and-packing)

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
[Standalone schedule](../rdp.md#covered-copy-triangle-and-fullsync-stall)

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
[Standalone schedule](../rdp.md#rdp-rectangle-fill-completion-cost)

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

## Fixed-phase shaded raster service

The scoped #1510 profile compares 16 and 240 shaded-Z command groups
at 160×32 and 208×52 pixels with H_START closed or open. Both qualified direct
NTSC SummerCart64 boots use an Expansion Pak, four neutral controllers,
the same isolated 4 Kbit EEPROM seed and a 30-second power-off interval.
The comparison uses one RDRAM list, the same 256-stride color and depth
addresses `1DD820/1EE020`, VI origin `1FE800`, and mode `00552078`.
The RSP remains halted and surface reads follow both completion taps.

The four repeated scenes hold their command and render hashes across
scanout. The shaded footprints covered 5,120 and 10,816 surface pixels.
The passive ares ledger records 32 spans and 1,312 visited words on
the narrow draws and 52 spans and 2,756 words on the wide draws.
It counts 2,048 triangles. Its guest packet exactly matches the
full-cost trial without the ledger.

The signed open-minus-closed differences below are CP0 Count at the matched launch
on the 190→192 transition. Absolute END-relative measurements,
signed comparisons and post-terminal bounds retain the full apertures.

| Footprint | Burst | Terminal CURRENT | Raw MI.DP |
| --- | --- | ---: | ---: |
| 160×32 | short | +31,089…+32,271 | +33,398…+34,570 |
| 160×32 | sustained | +452,723…+455,056 | +455,032…+456,970 |
| 208×52 | short | +58,353…+59,535 | +62,966…+64,140 |
| 208×52 | sustained | +966,895…+968,464 | +971,512…+972,682 |

The base-only ares trial puts the narrow sustained open raw DP
within roughly 20,000 Count of SC64. Its corresponding closed arm
is about 437,000 Count late. The full scanout charge increases the
narrow sustained open-minus-closed raw-DP contrast by about
96,000–98,000 Count over hardware. The wide sustained excess is
about 188,000–190,000 Count in these two scored boots. Both the terminal and raw-DP
contrasts show the residual. Baseline ares resolves no open/closed
contrast above its sample brackets.

The pinned Mupen64Plus replay completes the render witnesses and
reaches terminal CURRENT far earlier. Its measured opening Count
intervals end before the hardware intervals despite the same
half-line. The packet retains these apertures and the host comparison
marks them disjoint.

The ares and Mupen references use lock
`682ee47bed2d9e463396de5225e210a048b33f9012a9aee3aeb55d68116d79d4`.
The archive retains both exact physical packets, the reference build
receipts, both trial settings and the complete command census.
The two earlier calibration boots capture an additional wide sustained
closed timing at about 9.11 million Count to terminal CURRENT. The
ROM bounds retain that observation together with the 9.17-million
interval in the scored boots.

The exact scored ROM is `597295ca3f8ea1b72629734f80460a3c88bff70aeb04fa5aa3070c4de2028108`. The archived physical packets are
`4e3bea8a1bb5217e9d4d7918df1fdc882ff6fc2f2f4a0db829f7f04aea22a067`,
`203b1554c49c19f21646534b0e9fa2b48139b79e580f05f0aa2fc5acc6ff8234`.
The validation archive is at `Accu64Validation/runs/597295ca3f8ea1b72629734f80460a3c88bff70aeb04fa5aa3070c4de2028108/`.
[Scoped fixture and decoder](../rdp.md#raster-service-across-draw-footprints-and-bursts)

## Zero-width edge service by height

Two independent direct SummerCart64 NTSC Expansion Pak boots of
ZWE1 `35f85cea191eb184b3c06e440fc77223a28d31dcd5181f620b619ad47a0d9424`
passed 48/48 arms each. All 92 signed comparisons per boot had an
intersecting halfline-192 opening. Across both visits the common
edge-to-END bracket was +239…+270 Count, with a 1–2 Count END write
bracket. The list starts at `270000`,
with color at `260000`, depth at `280000`, and the fixed launcher at
`801A8000`. The 126-row clear leaves both guards before their reserved
boundaries. Both cold packets preserve the clear color and depth in
all coincident-edge and NoOp arms. The narrow arm colors the expected
footprint and retains the clear depth. Each completion had a fresh
raw DP interrupt and a verified ACK.

| Height | Closed terminal CURRENT | Closed raw MI.DP | Visible − closed CURRENT | Visible − closed raw MI.DP |
| ---: | ---: | ---: | ---: | ---: |
| 16 | 15,125–15,178 | 16,420–16,450 | +1,763…+1,988 | +1,952…+2,171 |
| 64 | 56,157–56,212 | 61,160–61,189 | +6,852…+6,963 | +7,569…+7,643 |
| 108 | 93,747–93,808 | 102,105–102,148 | +11,415…+11,750 | +12,489…+12,747 |

These are Count brackets from the same END schedule for the compare-only
coincident-edge lists. Increasing height from 16 to 64 and then 64 to
108 added +40,979…+41,085 and +37,535…+37,648 Count to closed
terminal CURRENT. The corresponding NoOp differences stayed within
±47 Count. Clearing just Z compare reduced those two height increments
to +20,766…+20,887 and +19,130…+19,265 Count, with identical clear
color and depth hashes.

Both pinned native engines completed 48 functional arms and intersected
all 96 hardware opening brackets. At 64 rows with H_START zero, ares
terminal CURRENT was −33,779…−33,676 Count relative to console, and
Mupen was −55,348…−55,277. The signed intervals, two console
packets, pinned native receipts and ungraded pilot are in the
qualification archive named by the integrated ROM SHA-256
`1b2758b4d3923294a353184e3b16fa7d81f24aa3715325c9bb1eb5e1079cf9f8`.

## Compare-only Z blending under AA0 scanout

Both SummerCart64 direct cold NTSC boots passed all 16 BVS1
arms with an Expansion Pak. The two reciprocal passes per boot
ran the same 4,304-byte #1140 lists and exact surface witnesses.
The scoped AA0 framebuffer at `227E40` is disjoint from the color
and depth targets at `260000` and `280000`. The commands remain
at `270000`. The fixed launcher at `801A8000` places the END
write on halfline 192 with opening brackets inside +238…+272
Count from the edge. All four pairs per arm have a common
opening interval. Both SP and AI are idle.

The signed differences below subtract the H_START-zero visit
in the same pass. Values include the independent Count
brackets for each event.

| Arm | Terminal CURRENT delta | Raw MI.DP delta |
| --- | ---: | ---: |
| Image read and force blend | +39,859…+40,305 | +43,332…+43,700 |
| Both bits cleared | +27,314…+27,644 | +29,752…+30,067 |
| Zero area | +6,715…+7,014 | +7,399…+7,638 |
| Padded NOP | +236…+332 | +290…+357 |

The blend-minus-bits-cleared interaction is +12,311…+12,902
Count at terminal CURRENT and +13,376…+13,739 at raw MI.DP.
At the +131,072 cut, the blended blank list has fetched 2,208
bytes. The visible list has fetched 1,840–2,048 bytes.
The bits-cleared visits give 2,768 and 2,608 respectively.
The raw brackets and device words accompany all cuts.

Both exact selected references under lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`
complete all arms with the original render and guard witnesses.
Both miss the paired timing checks. Their blended terminal
CURRENT contrast spans −33…+73 Count in ares and −44…+8
Count in Mupen. Their raw DP contrasts span −48…+29
and −108…+76 respectively.

The complete ROMs, ELF, handoff revisions, older stopped-VI
qualification and reference packet provenance are retained in
`Accu64Validation/runs/b00eee0f259e0b7f73c14c61597b1fa5d3de15250b39dac24e2bfb5e81dfc6c8`.
[Fixture and decoder](../rdp.md#compare-only-z-blending-under-aa0-scanout)

## Compare-only Z blending under AA0 scanout

Both SummerCart64 direct cold NTSC boots passed all 16 BVS1
arms with an Expansion Pak. The two reciprocal passes per boot
ran the same 4,304-byte #1140 lists and exact surface witnesses.
The scoped AA0 framebuffer at `227E40` is disjoint from the color
and depth targets at `260000` and `280000`. The commands remain
at `270000`. The fixed launcher at `801A8000` places the END
write on halfline 192 with opening brackets inside +238…+272
Count from the edge. All four pairs per arm have a common
opening interval. Both SP and AI are idle.

The signed differences below subtract the H_START-zero visit
in the same pass. Values include the independent Count
brackets for each event.

| Arm | Terminal CURRENT delta | Raw MI.DP delta |
| --- | ---: | ---: |
| Image read and force blend | +39,859…+40,305 | +43,332…+43,700 |
| Both bits cleared | +27,314…+27,644 | +29,752…+30,067 |
| Zero area | +6,715…+7,014 | +7,399…+7,638 |
| Padded NOP | +236…+332 | +290…+357 |

The blend-minus-bits-cleared interaction is +12,311…+12,902
Count at terminal CURRENT and +13,376…+13,739 at raw MI.DP.
At the +131,072 cut, the blended blank list has fetched 2,208
bytes. The visible list has fetched 1,840–2,048 bytes.
The bits-cleared visits give 2,768 and 2,608 respectively.
The raw brackets and device words accompany all cuts.

Both exact selected references under lock
`3173caabde481b0e0b9b06f7c87519eee62100ae0df71b6b10d6990f4a021f26`
complete all arms with the original render and guard witnesses.
Both miss the paired timing checks. Their blended terminal
CURRENT contrast spans −33…+73 Count in ares and −44…+8
Count in Mupen. Their raw DP contrasts span −48…+29
and −108…+76 respectively.

The complete ROMs, ELF, handoff revisions, older stopped-VI
qualification and reference packet provenance are retained in
`Accu64Validation/runs/b00eee0f259e0b7f73c14c61597b1fa5d3de15250b39dac24e2bfb5e81dfc6c8`.
[Fixture and decoder](../rdp.md#compare-only-z-blending-under-aa0-scanout)

## Textured depth placement across draw footprints

Two independent cold direct SummerCart64 boots on NTSC with an Expansion
Pak passed all 256 TZF1 visits, all five paired timing checks, and the
terminal-CURRENT-before-raw-DP check. Each boot completed both reciprocal
orders, with intersecting launch apertures for all five comparisons.
The short 16-draw shared-minus-split terminal penalty is
+20,334…136,719 Count across both boots. The sustained 240-draw penalty
follows the matched depth-pass and geometry profiles below. Each signed
interval covers both Z modes and both color regions.

| Footprint | Depth | H_START | Shared minus split at terminal CURRENT | Shared minus split at raw MI.DP |
| --- | --- | --- | ---: | ---: |
| 160×32 | Pass | Closed | +985,332…987,278 | +989,175…991,113 |
| 208×52 | Pass | Closed | +2,058,224…2,060,560 | +2,066,295…2,069,384 |
| 160×32 | Reject | Closed | +334,066…336,015 | +335,227…337,162 |
| 208×52 | Reject | Closed | +668,530…670,861 | +671,606…673,543 |
| 160×32 | Pass | Open | +1,057,519…1,063,696 | +1,062,136…1,068,295 |
| 208×52 | Pass | Open | +2,244,850…2,248,718 | +2,254,454…2,257,928 |
| 160×32 | Reject | Open | +386,291…389,391 | +388,215…390,919 |
| 208×52 | Reject | Open | +792,562…795,660 | +796,406…799,111 |

The wide-to-narrow placement ratio with depth passing is 2.086–2.091
closed and 2.112–2.126 open. The geometric footprint has 2.1125 times
as many covered RGBA16 words and 1.625 times as many populated spans.
Depth rejection leaves about a third of the placement penalty.
With placement, geometry, acceptance and launch held, the
interpenetrating-minus-opaque terminal contrast is −2,702…+2,320 Count.

Both consoles read CURRENT at START+400 at the first cut. At the
second cut, every narrow rejection visit reads START+640 and the
remaining visits read START+400. Raw MI.DP follows terminal CURRENT by
8,062–43,412 Count across the retained brackets.

The pinned native stacks match all 256 functional and surface results
and have intersecting launch brackets in both cold comparisons. Ares
matches all 256 first cuts and 192 second cuts per boot. Its placement,
depth acceptance and scanout contrasts remain inside the sampling
brackets, and interpenetrating mode adds up to 6.16 million Count.
Mupen64Plus shows early CURRENT progress in the same matrix and
collapses the placement and acceptance contrasts. The raw packets
retain all six ROM timing bits and the signed deltas per visit.

| Artifact | SHA-256 |
| --- | --- |
| TZF1 scope ROM | `6a79d30e41d925198c67d357c1ccae4fb6cd34dbe4081e07912850b21fd11722` |
| Console A | `4f5b3d41b3cc28118e743797568ebbf792633b10cf83b2b21610f95ada27d362` |
| Console B | `96390b522f8d09b3f95772e1a36c3d2bf8e35364662af16ab0e33ffea6c16105` |
| Ares packet | `f65218fba8e2ea491d6341d84d6f8adeeefb26d56b454202393463d793ef58e2` |
| Mupen64Plus packet | `27ec97a588ff1a62c09762e1693ea78a57ecb5769a5592f796bfd3b1b6547f22` |
| Native reference lock | `28ae0cd8fd4240750d91d1d3b519066dff273ec62afcdc706732ae06f840c751` |
| Updated handoff | `447eb7541d9c14121fcd90a5aabe70901e8eae8a9a1e5f2c6c6975c00ee34c21` |

The archive is
`Accu64Validation/runs/bcf89afbaa4b1f92b82bc2c0fe00c11732e5fd1458de06a5726c0744514676cc/`.
[Scoped fixture and decoder](../rdp.md#textured-depth-placement-across-draw-footprints)

## Narrow textured spans and split FullSync

TNZ1 is the on-demand `RUN 1510 00000004` profile. Two cold direct
SummerCart64 boots on NTSC with an Expansion Pak each passed all 448
matrix visits and 32 wide FullSync-offer visits. The pinned ares and
Mupen stacks completed the same visits and reproduced every command,
texture, color and depth hash. Both physical captures reached the
programmed starting halflines. Actual END opening brackets relative to
the edge span +240 to +274 Count at halfline 8 and +240 to +275 at
halfline 192. The two CURRENT observation windows across both boots
are +769 to +788 and +3,073 to +3,092 after END.

The table gives open minus closed H_START at the halfline-192 opening,
with shared color and depth placement and a far depth clear. It includes
both reciprocal draw orders, both Z modes and both visits per boot.

| Aligned qwords per span × populated rows per pass | Terminal CURRENT, Count | Raw MI.DP, Count |
| --- | ---: | ---: |
| 1 × 32 | +3,822 to +4,624 | +3,828 to +4,617 |
| 2 × 32 | +3,823 to +4,625 | +3,831 to +4,997 |
| 4 × 32 | +3,439 to +4,241 | +3,445 to +4,236 |
| 8 × 32 | +7,663 to +8,465 | +8,052 to +8,843 |
| 40 × 32 | +32,240 to +33,423 | +33,398 to +34,569 |
| 4 × 64 | +6,896 to +7,697 | +7,286 to +8,075 |

Moving the same covered words from 32 to 64 populated rows adds
+10,351 to +11,153 Count with open H_START and +11,117 to +11,919
with closed H_START at the active opening. With the near depth clear
the corresponding increases are +8,048 to +8,848 and +8,815 to
+9,617. Both captures resolve a speedup from split depth placement for
the 1- and 8-qword shared-origin controls. For far depth with H_START
open these are 2,672–3,857 and 12,657–13,840 Count respectively.
Every reciprocal draw-order terminal bracket includes zero. At the
border launch, the far 1-, 2- and 4-qword contrasts also include zero
at terminal CURRENT.

At the active launch, the 1-qword far-depth blank and visible cursors
agree at both cuts. In the near-depth pair the visible cursor is 80
and 240 bytes behind at the two cuts. Both emulators show no resolved
visible-minus-closed terminal penalty in the active launch cohorts.
Ares matches 395 and 396 of the first-cut cursors and 232 of the
second-cut cursors per boot. Mupen is ahead of both physical cursor
samples in all 448 visits on both boots.

In the wide control, all console visits have already reached the first
offered END at the first cut. It is START+224 with the single offer
and START+216 with the split offer. The captured final-row color is
still the clear value at all sampled cuts through +12,374 Count. The
split FullSync write occurs at +18,480 to +18,489, and both offer
orders see raw MI.DP at +38,081 to +38,479 closed and +42,689 to
+43,087 open. Per-pair split-minus-single IRQ brackets span −395
to +397 Count. Final pixels, depth and guards match. These samples
separate initial command fetch, final-row visibility and the interrupt.
The first positive pixel observation is the settled check.

The configured ROM SHA-256 is
`171e3f868d71c4f729987c80d86e0191e3f76f3cb2efd7fc70cdda871941bcab`.
The original TNZ1 request revision addressed is
`e55eba2ebe3c732b5e3c39b272889f1d9d9d8580e38b856c6d789dcf9b07bd8d`.
The raw capture archive includes actual phase intersections, signed
native comparisons and standalone decoders. [Scope and usage](../rdp.md#narrow-textured-spans-and-split-fullsync)

## Shaded span edge words at fixed coverage

Two NTSC Expansion Pak direct SC64 cold boots of TEW1 each completed
all 96 visits. The original opaque Z mode, fixed color and depth
addresses, two bands, pass count and list length stay fixed. Every
four-pixel far-depth visit changed exactly 128 color and 128 depth
pixels. Every eight-pixel far-depth visit changed 256 in each image.
The near-depth visits leave both planes at their clear values.

The integer four- and eight-pixel translations at halfline 192 give
zero-spanning paired terminal and raw MI.DP windows. An inset of
one quarter pixel changes timing at the same verified coverage.
These ranges use matching END openings on each boot with H_START
open at halfline 192.

| Matched contrast | Depth clear | Terminal CURRENT Count | Raw MI.DP Count |
| --- | --- | ---: | ---: |
| Four pixels, translated minus aligned | Far | −398…+400 | −393…+392 |
| Aligned inset minus aligned integer | Far | +370…+1,552 | +759…+1,546 |
| Translated inset minus translated integer | Far | +2,671…+3,470 | +2,679…+3,467 |
| Inset translation, two words minus one | Far | +1,519…+2,703 | +1,527…+2,315 |
| Inset translation, two words minus one | Near | +1,138…+2,318 | +1,142…+1,928 |

The aligned four- and eight-pixel controls reproduce the matching
TNZ1 command, texture, color and depth hashes in all 32 corresponding
visits on each calibration boot. Both selected native configurations
agree on all 96 command, surface and edge witnesses. At the same
visible far-depth opening, selected ares reports −6,540…−5,746 Count
for the aligned inset at terminal CURRENT and +5,361…+6,156 Count
for inset translation. The selected Mupen64Plus brackets span zero
for those two contrasts.

The two initial direct-console packets are
`310cc8da5f9979e91e9f9258b21ac2cf15543ca8d98286473ef095f3fd94d2da`
and `b08aa449e76f822d2afd4115b1da1e1f2a5871d10bd9a19a4134a47f976f25bf`.
The calibration scope ROM SHA-256 is
`f30e8ddc7114a38ba31f5838e9fef706869793174b1fcd8f3ca0a5ee32e5485b`.
[Fixture and decoder](../rdp.md#shaded-span-edge-words-at-fixed-coverage)

The final graded ROM passed all 96 visits on a third direct cold
boot. The calibrated signed contrasts grade terminal CURRENT and
raw MI.DP separately. The installed collector, fractional geometry
and rendered pixels are unchanged from the calibration. Both
selected native replays retain the functional checks and both
timing bits fail on each.

| Final artifact | SHA-256 |
| --- | --- |
| TEW1 scoped ROM | `b80f847321b506b36384f0c3b08db1c5ea0cb94a343265ae54757a5cc3292bab` |
| Third cold packet | `0a04ea4eab6d3caab632ff92845a18e442fae1ddc66ecf39535c5b3eb66450c7` |
| Selected ares packet | `ec85209e9bd9be00a2cbceb36511546d2006d8d14d8ea54807c9e842c5550c90` |
| Selected Mupen64Plus packet | `dce276931fe73a56dfa3ecdbc5bd6733ac5c605101a6ac98ae7eb2bf3e6abaa8` |

All matched openings, cursor cuts and signed contrasts are archived
under the integrated ROM SHA-256
`1090fd45550e92d9b6e7aca6d40081910844426eed070c457983328369cac5af`.

## Shaded edge inset with AA and image reads controlled independently

Both cold TEW2 calibration boots and both graded cold repeats
completed 72/72 visits. The runs use direct NTSC SummerCart64
with Expansion Pak. They hold H_START closed and offer the
same 32 shaded textured draw groups at the halfline-192
aperture. TEW2 uses the original installed CPU sampler. All
three modes agree on color and depth words within each
alignment and depth clear. Near-clear draws change no pixels,
and far-clear draws change all 128 in each plane.

The following signed inset-minus-integer intervals are in
CP0 Count. They enclose both insets and both reciprocal
visits on the two graded boots.

| Mode | Depth | Aligned CURRENT | Translated CURRENT | Aligned MI.DP | Translated MI.DP |
| --- | --- | ---: | ---: | ---: | ---: |
| Original | reject | +753…+1936 | +1902…+3087 | +760…+1930 | +2293…+3082 |
| Original | pass | +753…+1553 | +2287…+3087 | +758…+1546 | +2294…+3083 |
| AA_EN clear | reject | +750…+1935 | +1903…+3087 | +1141…+1930 | +1909…+3083 |
| AA_EN clear | pass | +753…+1552 | +2288…+3087 | +759…+1545 | +2294…+3083 |
| IM_RD clear | reject | −786…+16 | −399…+401 | −393…+393 | −396…+394 |
| IM_RD clear | pass | −1551…−752 | −399…+400 | −1546…−758 | −392…+394 |

The realized early read apertures enclose +769…787 and
+3073…3092 Count from the END offer. The END opening encloses +240…275
Count from the observed halfline edge.

With image reads enabled, the reject insets leave CURRENT 80
bytes behind at the +768 Count sample and 240 bytes behind at
+3072, with either AA setting. Clearing IM_RD brings both of
those differences to zero. All pass arms also tie at those
early cuts. The terminal and raw MI.DP eighth-to-quarter
intervals include zero for every mode, alignment and clear.
The timing identifies an IM_RD-dependent edge cost in this
workload. The underlying request sequence remains unresolved.

All 16 matching original-mode TEW1 rows on each graded boot
intersect the archived TEW1 terminal and raw MI.DP brackets
and preserve the command, texture and surface witnesses.

The two pinned native stacks match all 72 data witnesses and
all launch brackets, and each misses both guest timing bits.
For each graded console boot, both engines intersect 12 of 48
signed inset-minus-integer raw MI.DP brackets. Across the 32
mode-change contrasts in each boot, ares intersects 16 and
Mupen intersects 20. The selected lock SHA-256 is
`75c8a87ad38612cfa6822af29d9f965a2f0bedaab236e88f15a38d99eaaa6649`.

The configured cartridges, raw packets and paired timing
comparisons are archived under integrated ROM SHA-256
`e8df7cdec2721fe507e0ae49c4bb90fcad19b1147103f9417455ec07617faf09`.
[Fixture and decoder](../rdp.md#shaded-edge-inset-with-aa-and-image-reads-controlled-independently)

## Shaded edge raster X and framebuffer lanes

Both NTSC direct SummerCart64 cold boots passed 136/136 TEW3
visits and the linked TEW2 anchor. The END offers opened +240…274
Count from the halfline-192 edge. Early CURRENT apertures were
+769…788 and +3073…3092 Count from END. The fixed CPU sampler
at `801A8000` retains the original machine words. SP stays halted
and the horizontal scanout window stays closed.

The fixed-X lane pair uses identical draw bytes. Its four-pixel
spans touch one versus two 64-bit words in each plane. Its
eight-pixel spans touch two versus three with the same endpoint
lanes. The reciprocal X pair uses the same exact physical
addresses and returns identical color, Z and guard words. The
passing pixels settle at color `B801` and Z `1CA0`.

For the quarter-inset reject arms, these signed envelopes include
both X positions or both lanes, both reciprocal orders, and both
cold boots. Positive Count marks a later edge. Negative CURRENT
bytes mark a smaller DPC CURRENT advance at the cut.

| Contrast | IM_RD | CURRENT bytes, first cut | CURRENT bytes, second cut | Terminal Count | Raw MI.DP Count |
| --- | --- | ---: | ---: | ---: | ---: |
| Lane 1 minus lane 0, 4 pixels | Set | −32…−16 | −80…−32 | −400…+401 | −395…+394 |
| Lane 1 minus lane 0, 4 pixels | Clear | 0 | 0 | −399…+400 | −393…+395 |
| Lane 1 minus lane 0, 8 pixels | Set | −48…−24 | −240…−176 | +367…+1167 | +374…+1160 |
| Lane 1 minus lane 0, 8 pixels | Clear | −80 | −160 | −15…+785 | +375…+1162 |
| X17 minus X16, same lane, 8 pixels | Set | 0…+24 | 0…+56 | −399…+400 | −393…+395 |
| X17 minus X16, same lane, 8 pixels | Clear | 0 | 0 | −400…+400 | −395…+394 |

Every arm already shows progress at the first cut. The first-advance
Count brackets overlap, while the first-cut byte counts resolve a
lane-dependent lag. Clearing IM_RD leaves the eight-pixel raw DP lag.
Its terminal CURRENT brackets overlap in that mode. The four-pixel
AA-off repeat retains the original inset contrast within the paired
brackets. The shared stride moves the effective color and Z lanes
together, so the lane penalty measures their combined traffic.

The TEW2 anchor intersects both archived boots for terminal CURRENT
and raw MI.DP, with identical command, texture, color, depth and guard
witnesses. The original TEW2 selector and timing score remain separate.

The two engines pinned by the TEW2 lock
`75c8a87ad38612cfa6822af29d9f965a2f0bedaab236e88f15a38d99eaaa6649`
complete every visit with all command and surface witnesses matching
both console boots. Both early cuts and all launch brackets intersect.
Each engine fails the new progress and IRQ checks. Mupen has zero
lane contrast at both cursor cuts and its raw DP intervals span zero.
Ares reports +2675…+3853 Count at X=16 and −4623…−3442 at X=17
across the two IM_RD settings, where both physical signs are positive.

| Artifact | SHA-256 |
| --- | --- |
| Integrated ROM | `2beaa0adec93e53115dd47ea79aaeb528f7d5acaddca5d7d55bcab59db9d4a5f` |
| Cold mailbox ROM | `c1e95d409908075e4da326d1e97f8d0f647117432d1d37b5286b2d347d498b2c` |
| Cold packet A | `e823e4fbebcc3a54e09bfad324c6ca46f2b60228662dff718d01e74727fcddf3` |
| Cold packet B | `4e0da7cee65ad0ee4959dce6302fcaff3a3125d193d1e004a557c38ea55d3d9e` |
| ares packet | `90eb1fcddf57ca4c3c7b3c86e2e106018b35fe6a2c4547fb6dda3381ae7e6812` |
| Mupen packet | `5c0e8378fef9b90f688314b873b24cc9e1087b03ee2c9587cc72f4da8c0c0ce1` |

[Fixture and decoder](../rdp.md#shaded-edge-raster-x-and-framebuffer-lanes)

## Mid-field VI writes with live DPC traffic

The qualified VDT1 ROM ran on the NTSC Expansion Pak N64 via
direct SummerCart64. Three independent cold packets each
completed all 56 visits.
At live halfline 400, the END offer enclosed +2084…2122 Count
and the VI write enclosed +2422…2461 Count from the edge. The
draw visits all reached the same pre-write CURRENT at START+400.
The target store, observer load and dependent ring entry execute
at cached PCs `801A81B4`, `801A821C` and `801A82AC`.

The following signed Count differences compare each write with
the same register's rewrite, using paired write and observer
apertures. The terminal CURRENT and raw MI.DP rows come from
separate visits.

| Work and measurement | H_START zero | Pixel type zero |
| --- | ---: | ---: |
| Textured draw, terminal CURRENT | +4595…+5135 | −21514…−20851 |
| Textured draw, raw MI.DP | +4471…+5384 | −21259…−20857 |
| Textured draw, 64 CPU loads | +19…+43 | −201…−177 |
| NoOps, terminal CURRENT | −15…+270 | −398…−114 |
| NoOps, raw MI.DP | −138…+136 | −520…−250 |
| NoOps, 64 CPU loads | −38…−14 | −187…−170 |
| Parked DPC, 64 CPU loads | +106…+130 | −159…−141 |

The NoOp table uses matched Count apertures. In the third boot,
the pixel-type-zero NoOp pairs also match pre-write CURRENT at
START+800. Those pairs give −397…−116 Count to terminal CURRENT
and −519…−250 to raw MI.DP. The other NoOp pairs retain their
actual pre-write cursor.
The CPU ring sees the pixel-type difference with DPC parked.
The much larger draw timing differences accompany identical
command bytes, color and depth hashes and guard words.

The two reference engines under lock
`72b80a17b7add69d7edbed8577049899403dbbfd6ecab29af82f5521754a4be1`
complete all 56 visits with the same command, surface and device
witnesses and intersect the console's write and observer apertures.
Both reject the timing score. Their draw terminal and IRQ
contrasts span zero for both writes. Their parked 64-load
pixel-type contrasts are +1 Count on ares and −1…0 on Mupen.

| Artifact | SHA-256 |
| --- | --- |
| Integrated ROM | `9b697731ec735e64d319876a4b1143ff42e6d0593ab6b24b87ca2ed200c6ebad` |
| Cold mailbox ROM | `67d0d258aa254151c18b1f4ba6e0fe41ae7f8444429cb66b82dd39aef587bd43` |
| Cold packet A | `6c8edd2c68bfc8e4cb023513a7779f2c57005bd68808d3ef28da09599e183ee7` |
| Cold packet B | `a6c07aca02dadac667ec2e5c12dd669176d21547e27fb22e35cb37bd98932102` |
| Cold packet C | `4deca0b18ece7f0096c6739ec16f6c9d6b59be3c2a4404a760e0bb2dc5a76656` |
| ares packet | `fce7aa18ba1cdfa53155089b13abd0029023840ff9ffb286859ae16e06ceee5d` |
| Mupen packet | `e7cb208a2d089fe65ef5d4286d9cd3c9c596c75606eaeee6a4e3bbbc99bab6cb` |

[Fixture and decoder](../rdp.md#mid-field-vi-writes-with-live-dpc-traffic)

## Live VI writes with 12 and 24 textured draws

VDT2 passes 64 visits on each of two cold direct NTSC
SummerCart64 boots. Both draw counts use the VDT1 resident
TMEM and aligned 96×24, no-Z geometry. The common command
prefix hashes to `9FBEC1B5` and the full output color hash is
`1D5B41C5` in every visit. All shade, texture, depth, and
guard witnesses pass.

The measured END aperture spans +2,084…+2,122 Count from the
halfline-400 edge for both gates. The first gate writes at
+2,422…+2,461 Count. Its pre-write beam is 400 and its
CURRENT is START+400 bytes. The second gate writes at
+14,710…+14,749 Count, with pre-write beam 408 and
CURRENT at START+720 bytes. The later sample records 320
additional bytes admitted at CURRENT. It leaves individual
raster retirement unobserved.

The table gives signed Count against the same-register rewrite.
Terminal CURRENT and raw MI.DP come from independent visits.

| Draws | Gate | H_START zero, terminal | H_START zero, raw DP | Pixel-type zero, terminal | Pixel-type zero, raw DP |
| ---: | --- | ---: | ---: | ---: | ---: |
| 12 | Original | +1,137…+1,806 | +1,402…+1,927 | −5,775…−5,234 | −6,664…−6,391 |
| 24 | Original | +3,057…+3,727 | +3,319…+3,974 | −12,812…−12,275 | −13,321…−12,791 |
| 48 | Original VDT1 | +4,596…+5,004 | +4,601…+5,384 | −21,516…−20,979 | −21,130…−20,855 |
| 12 | Later | −3,853…−3,441 | −4,743…−4,472 | −3,982…−3,697 | −5,003…−4,727 |
| 24 | Later | −10,507…−10,099 | −10,885…−10,486 | −11,279…−10,742 | −11,529…−11,128 |

The 24-minus-12 change in the pixel-type raw DP contrast is
−6,929…−6,130 Count at the original gate and −6,802…−6,130
at the later gate. These differences use intersecting offer, write,
pre-write and first-poll apertures at the same CURRENT within each
gate. The H_START contrast reverses sign at the later gate. The
original VDT1 NoOp and parked visits passed as part of its independent
56-visit holdout.

The ROM, ELF, signed comparisons and receipts are archived under
`Accu64Validation/runs/4d444de104e154a0eeda48a6687c82bdec5f3a953fcbb6b353c3fb399125d2d9/`.
The addressed handoff revision is
`0c97e75202eb636b2c0fe1655162938af3a7284e0439bc4bdb47679fa9f48af5`.

The selected ares and option-off trial VDT2 packets are identical.
The trial rebuild uses the same sealed inputs, source edits and
recipe as the original VDT1 experiment. Its Vulkan object hash
differs and it reproduces all three archived VDT1 packets byte
for byte. On VDT2, each configuration retains all 64 visits and
matches both console packets' command, surface and guard witnesses.

Both rates miss all 16 matched raw DP pixel-type contrasts.
The 85% trial overstates the speedup by 1,002–3,220 Count,
but its absolute pixel-type-zero IRQ still arrives 631–1,933
Count late from END. The 90% trial understates the speedup
by 492–2,839 Count and arrives 2,806–7,053 Count late.
The horizontal-only contrasts also miss in every matched
raw DP comparison. The signed and absolute residuals are
archived separately.

## Textured right-edge boundary

TEW4 keeps the TNZ1 texture, opaque 0F render state, shared
color/depth placement and 6,920-byte command footprint. X=16
is fixed. The actual right edges are X=19, 20, 21, 47, 48, 49.
Each of two cold direct SummerCart64 boots passed all 72 visits.
The command and surface hashes, row masks and guard words match
between independently timed observers, reciprocal orders and boots.
All 72 same-key offers and all 48 early cuts match across boots.

The archived TEW1 before/on, TEW2 fractional inset and IM_RD,
and TEW3 fixed-X lane packets provide independent controls.
The existing captures check the edge costs with the written
footprint held constant and the effect of moving the physical
lane. All five archived packets were checked offline.
[TEW1](#shaded-span-edge-words-at-fixed-coverage),
[TEW2](#shaded-edge-inset-with-aa-and-image-reads-controlled-independently),
[TEW3](#shaded-edge-raster-x-and-framebuffer-lanes).

The passing adjacent color word at either boundary is
`B801296B296B296B` on 24 rows and `C001296B296B296B` on eight.
The adjacent depth word is `3540FFFCFFFCFFFC` on all 32.
The two colors follow the fixed square dither in the primer.
Only lane zero changes. The corresponding words remain fully
clear in the before/on and rejected arms.

The first table gives signed terminal CURRENT and raw MI.DP
changes with measured offer apertures intersecting. Each value
is in CP0 Count. Terminal CURRENT and raw MI.DP each have their
own replay, using a 96-Count target cadence.

| Pixel span change | Passing terminal | Rejected terminal | Passing raw MI.DP | Rejected raw MI.DP |
| --- | ---: | ---: | ---: | ---: |
| 3 to 4 | −1,358…−947 | −1,357…−1,040 | −1,354…−1,143 | −1,351…−1,141 |
| 4 to 5 | −207…+205 | −207…+111 | −105…+105 | −106…+104 |
| 31 to 32 | +18,227…+18,544 | +18,321…+18,541 | +18,615…+18,824 | +18,904…+19,114 |
| 32 to 33 | +7,091…+7,500 | −109…+111 | +7,287…+7,496 | −105…+105 |

Across both boots, the surviving paired offer intervals lie
between +240 and +273 Count from the beam edge. The rejected
3-to-4 case advances CURRENT by 80 and 240 bytes at the two
early cuts. The rejected 31-to-32 case has equal first CURRENT
and is 160 bytes behind at the second cut. Both passing sweeps
and both past-minus-on pairs retain the same early cursors.

The 31-to-32 change still touches eight aligned words per row
when passing. The same additional delay appears when all pixels
fail Z and the masks in both planes are zero. The 32-to-33
change adds a ninth written word and a resolved delay only in the
passing arm. The 4-to-5 change also adds one written word but
all matched completion intervals span zero. These samples resolve
timing steps and output footprints. They leave individual memory
request addresses and masks unobserved.

Both selected native stacks under lock `97ec2eb66f39` match all
72 command and surface witnesses and launch apertures against
both boots. Ares matches 28 of 48 early CURRENT cuts and times
3 to 4 at +5,457…+5,678 Count passing. Its 31-to-32 terminal
steps are +5,364…+5,583 passing and +370…+591 rejecting. Mupen
has no resolved timing step and matches none of the early
CURRENT cuts. Both report the guest's timing failure bit with
all functional guards passing.

The exact ROM and signed results are retained under
`Accu64Validation/runs/undefined/`.
The request revision is
`c4383847784a0eaccb5b7255ae46d848a2a3299090e4cb5782c2a4f39badb09e`.

[Fixture and decoder](../rdp.md#shaded-texture-right-edge-at-a-memory-word-boundary)

## Textured boundary timing versus draw height

Both direct SummerCart64 cold boots passed all 132 TEW5 visits.
The wide matrix holds H_START closed at halfline 192 and compares
32 draws of 16 rows, 32 draws of 32 rows, and 64 draws of 16 rows.
The last two visit 1,024 populated spans with identical final color
and Z. Their command footprints are 6,920 and 13,832 bytes.
Every tested geometry retains the same TEW4 mode, X position and
physical surfaces. The boundary qwords and coverage guards agree
across both boots. At width 33 with passing depth only lane zero
of the adjacent word changes.

The table gives signed, phase-matched terminal CURRENT differences
in CP0 Count. Raw MI.DP uses separate visits.

| Geometry | 32 minus 31, pass | 32 minus 31, reject | 33 minus 32, pass | 33 minus 32, reject |
| --- | ---: | ---: | ---: | ---: |
| Short | +18,225…+18,543 | +18,321…+18,541 | +7,185…+7,501 | −109…+110 |
| Tall | +36,082…+36,491 | +37,233…+37,550 | +14,674…+15,085 | −111…+111 |
| Split | +37,138…+37,553 | +37,233…+37,454 | +14,581…+15,181 | −111…+110 |

At equal span count, splitting the tall draws adds
+3,058…+4,524 Count to terminal CURRENT with passing depth and
+3,824…+4,141 with rejection. Raw MI.DP moves +1,335…+2,121
and +2,199…+3,080, respectively. The additional draw and PipeSync
commands account for the list difference within this control.

For the halfline-8 pair, the post-observer beam reads halfline
10 after the early visit and halfline 30 after either completion
visit. The programmed vertical start is 37. Every open-minus-closed
and width-5-minus-4 timing interval includes zero. Terminal
contrasts are within −110…+110 Count and raw MI.DP within
−106…+105. All 88 early CURRENT cuts and 132 launch apertures
match across cold boots.

The sealed reference lock is `8c01b1e67e7e`. Ares and Mupen match
all launch openings and settled payloads against both cold boots.
Ares matches 68 of 88 early cuts and Mupen matches zero. Both
fail the guest timing bit. For tall rejected draws the 32-minus-31
terminal bracket is +660…+877 Count on ares and −100…+100 on
Mupen. The sealed engines both preserve the near-zero border
contrasts.

The qualified ROMs and raw observer brackets are retained under
`Accu64Validation/runs/652a33c2deca518a5aed545ab376185fc864c7ea2d7c046734d74ff08682a715/`.
The addressed request revision is
`df5bd7f8692d07eebbd744ff2ccad4456e813538d31896ce7634b47ccd70a7aa`.

[Fixture and decoder](../rdp.md#textured-right-edge-service-by-span-height-and-draw-count)

## Repeated mapped LoadBlock and triangle composition

Two independent NTSC SummerCart64 direct cold boots passed all
36 MTC1 visits and all output and interrupt guards. At halfline
192 with H_START closed, one mapped END offers 16 groups and
FullSync. Each group holds a LoadSync, a 2 KiB RGBA16 LoadBlock
or NOP, and four triangle slots. The masked and live lists keep
the command, source and color placements and total length fixed.

| Triangle slots | Upload minus masked terminal CURRENT | Upload minus masked raw MI.DP |
| --- | ---: | ---: |
| Load only | +9,489…+9,710 | +10,165…+10,377 |
| Zero-area triangles | +9,683…+9,905 | +10,263…+10,473 |
| Flat draws | +9,681…+9,904 | +10,263…+10,473 |

Intervals are signed CP0 Count from both reciprocal visits on
each cold boot, with intersecting measured END openings. Terminal
CURRENT and raw MI.DP come from separate observer visits.
Subtracting the load-only contrast gives the following paired
interactions.
Every paired interaction interval includes zero at this sampling cadence.

| Triangle slots | Terminal interaction | Raw MI.DP interaction |
| --- | ---: | ---: |
| Zero-area triangles | −27…+416 | −114…+308 |
| Flat draws | −28…+414 | −114…+308 |

Independent DPC_STATUS taps see TMEM_BUSY at 12/24
upload cuts and 0/24 masked cuts. The settled DPC_TMEM
counter advances by 13,260…13,456 ticks in the upload arms and
0 in the masked arms. The packet retains both full status
words and their Count brackets per status visit.

The selected ares and Mupen64Plus stacks under lock
`9c422b2762c8` complete all 36 functional visits. Both fail
the terminal and IRQ timing checks. Ares has no resolved
upload contrast. Mupen reproduces most of the upload cost
and remains early in the triangle terminal contrasts and the
raw MI.DP contrasts.

The exact ROMs, two cold packets and signed comparisons are
under `Accu64Validation/runs/ade069223ec93ce1270fd630e71cada1f974d55a4c1ab24763612f666eb20ab9/`.
The addressed request revision is
`3bd0ce373349922145b61ca78c42786fed49ba75618856e5efc042f81332bca2`.

[Fixture and decoder](../rdp.md#repeated-mapped-loadblock-and-triangle-composition)

## Mapped LoadBlock during visible scanout

Two direct NTSC SummerCart64 cold boots passed all 96 MTV2 visits.
Both origins use identical 320-wide RGBA16 scan data, the same
halfline-192 END aperture and the same mapped MTC1 workload.
Both scan planes use 2 KiB pages disjoint from the texture at
`57F000`. The `550000` plane shares the texture's 1 MiB address group.

The table gives the increase in the upload-minus-mask cost when
H_START opens. Each signed CP0 Count range comes from intersecting
END apertures within a reciprocal visit. Terminal CURRENT and raw
MI.DP use independent visits.

| VI origin | Triangle slots | Terminal CURRENT | Raw MI.DP |
| --- | --- | ---: | ---: |
| `1FE800` | Load only | +741…+1,276 | +848…+1,361 |
| `1FE800` | Zero-area triangles | +742…+1,372 | +847…+1,361 |
| `550000` | Load only | +1,603…+2,044 | +1,520…+1,939 |
| `550000` | Zero-area triangles | +1,506…+1,947 | +1,613…+2,032 |

The difference of those increases, `550000` minus `1FE800`,
is +329…+1,301 terminal Count for load-only and
+134…+1,205 for zero-area triangles. The zero-area draw-by-scanout interaction
includes zero in 32 of 32 matched brackets.
The packet preserves the durations of the masked and upload arms
and the individual opening and post-observer beam samples.

Masked DPC_TMEM deltas are zero. With uploads, opening scanout
moves the settled counter at `1FE800` from 13,224…13,454
to 14,724…14,884 ticks and at `550000` from
13,288…13,478 to 15,684…15,874 ticks.
The independent TMEM_BUSY taps retain the full DPC_STATUS
readbacks. They see BUSY in 45/64 upload cuts and 0/64 masked cuts.

The qualified ROMs, packets and exact native comparisons are
under `Accu64Validation/runs/e56d1562ca91c986c21b7683d7b08049029c7df49c53dba9924892fa5109bfd1/`.
The addressed request revision is `f7a750b8def972011bab110e14bab97dcfd6291a3ba161df85d166a0d59ba3d9`.

[Fixture and decoder](../rdp.md#mapped-loadblock-during-visible-scanout)

## Empty textured triangles during mapped uploads

MTE1 (#1510 parameter `0000000C`) passed all 96 visits on each
of two direct cold SummerCart64 boots and the selected ares and
Mupen builds. Each physical packet has a common END aperture
at +241…+271 Count on halfline 192. The 96 corresponding visits
match across boots and with each emulator on the recorded launch
brackets and all command and final image witnesses.

The table gives signed 0E or 0F minus 08 with uploads masked.
Each interval combines the reciprocal paired bounds from both
cold boots. The opcode substitutions keep total mapped qwords
and slot starts fixed. They also change how many of the qwords
are separate NoOps, so the intervals describe complete lists.

| Scanout | Draw | Terminal CURRENT, Count | Raw MI.DP, Count |
| --- | --- | ---: | ---: |
| Closed | 0E | −782…−468 | −775…−470 |
| Closed | 0F | −590…−370 | −584…−280 |
| Visible | 0E | −494…−179 | −487…−89 |
| Visible | 0F | −302…−80 | −392…+7 |

Adding uploads with scanout closed increases raw MI.DP by
+10,359…+10,567 Count in the padded NoOp list. Relative to that
upload effect, the 08, 0E and 0F lists add respectively
+178…+690, +175…+594 and +175…+593 Count. Opening H_START
adds to the upload cost in every mode. The change in the
draw-specific part of that cost has 24 of 24 intervals
containing zero across both boots and both timing endpoints.

In the independent TMEM-status visits, uploads increase settled
DPC_TMEM by 13,288…13,334 ticks closed and 14,402…14,768 visible.
Both physical boots report zero in all masked visits. The exact
selected emulator stacks report zero DPC_TMEM delta throughout.
Their raw MI.DP contrasts between empty draw classes contain zero
at both H_START settings. Selected ares does show an earlier
terminal CURRENT on 0F even though its raw MI.DP is unchanged.

The cold mailbox ROM SHA-256 is
`86f521244f520ec9da13dc6ea2fe81087a9d2ddff3e1edfbcbe82d35ebd254b5`.
The reference lock is
`82d948d06874469ff061723346e95c866ba861e321dfbc6c377185b20a43d451`.
Raw packets and signed timings are archived under integrated ROM
SHA-256 `975cc387255b073e8e4c0289cf4fcfbc918689df44c92cf5e94de4f64364d620`.
[Fixture and decoder](../rdp.md#empty-textured-triangles-during-mapped-uploads)

## Mixed Z words within narrow textured spans

ZWM1 (#1510 parameter `0000000D`) passed the 160 functional visits
and the timing grade on each of two independent scored cold NTSC
SummerCart64 boots. The paired visits share an END aperture of
+241…+271 Count at halfline 192. The exact TNZ1 list, the verified
depth masks, and the final coverage witnesses match across boots.
Every condition accepts 512 pixels and 128 aligned qwords in each
plane. The guest requires at least +7,000 Count at the lower end
of each paired timing interval.

| Placement | H_START | Alternating minus clustered, terminal CURRENT | Alternating minus clustered, raw MI.DP |
| --- | --- | ---: | ---: |
| Same 2 MiB region | Closed | +11,602…+12,399 | +11,703…+12,392 |
| Split 2 MiB regions | Closed | +7,474…+9,038 | +7,574…+9,225 |
| Same 2 MiB region | Open | +14,771…+16,814 | +15,541…+17,479 |
| Split 2 MiB regions | Open | +8,815…+9,901 | +8,632…+9,703 |

All values are CP0 Count. The table combines both polarities
and reciprocal visits at each placement and beam state. Every
paired early CURRENT sample is equal at both +768 and +3,072
Count. Moving depth alone to `0x790820` reduces the terminal
ordering effect by 2,565…7,998 Count in the matched four-arm
comparisons. The raw DP edge retains its own observations.

Both console boots see the complete accepted qword in every
eligible sparse color and depth visit. Rejected qwords retain
their initial values. With intersecting read apertures, ares
still returns the initial qword in all 16 eligible +768
visits per plane and sees the changed qword at +3,072. Mupen
matches the observed early and late acceptance states. Both
emulators match all final payload witnesses and have signed
timing contrasts spanning zero, missing the separate timing
grade. The two addresses and read times bound those observations.

The scored cold mailbox ROM SHA-256 is
`39d7fc685c979001273b05403cc4c59ee0faf0f555676b91428b2ae1edea1638`.
The reference lock is
`82d948d06874469ff061723346e95c866ba861e321dfbc6c377185b20a43d451`.
The integrated archive is keyed by ROM SHA-256
`6422f8cc49b39ce55d41dae50445ed9291aaceb8803d9ded6c1d2f2e94a07c52`.
It retains the two unscored calibration boots, all scored packets
and the independently decoded TNZ1 holdout.
[Fixture and decoder](../rdp.md#mixed-z-words-within-narrow-textured-spans)

## Single SP read during matched mapped END offers

SSP1 (#1437 parameter `00000015`) passed 1,760 visits on each of two
direct NTSC SummerCart64 cold boots with an Expansion Pak. The RDS1
texture and 192×88 0F geometry use the same command and surface addresses
in every pair. CPU-issued 320-byte SP reads and SP_MEM_ADDR shams share
a Count schedule while the RSP is halted. H_START closes or opens after
an empty field, retaining a live progressive beam in both cohorts.

The parked draw bounds below combine the read brackets from independent
visits. The early command frontier stays at START+400 at the plateau cut.
These observer windows describe publicly visible state and can overlap
across separate visits.

| H_START | First fetch | First color | First depth | Beyond START+400 | Last color |
| --- | ---: | ---: | ---: | ---: | ---: |
| Closed | -115–42 | 138–352 | 138–348 | 60,541–60,657 | 60,559–60,682 |
| Open | -136–72 | 144–365 | 144–361 | 68,645–68,735 | 68,326–68,591 |

At the tag after START+400, bracket subtraction gives the following
signed active-minus-sham intervals in Count, with the number of bounded
pairs in parentheses. A pair enters this table when actual first END,
successor END and SP or sham offer brackets intersect. The archive keeps
the two launch directions, both boots, the inert controls, separately
timed color and depth changes, and read openings for every pair.

| Planned SP offset | Closed, in-page | Closed, seam | Open, in-page | Open, seam |
| ---: | ---: | ---: | ---: | ---: |
| -80 | -51 to +51 (2) | -51 to +53 (2) | -53 to +54 (2) | -74 to +52 (3) |
| +16 | +8 to +114 (4) | -14 to +151 (4) | -52 to +60 (2) | -51 to +58 (2) |
| +112 | -10 to +95 (4) | -9 to +94 (3) | -75 to +51 (3) | -52 to +54 (3) |
| +256 | -13 to +94 (4) | -17 to +86 (1) | -52 to +52 (2) | -51 to +77 (3) |
| +60,608 | -91 to +93 (3) | -91 to +93 (2) | -51 to +53 (2) | -56 to +169 (2) |
| +68,736 | -55 to +55 (2) | -54 to +54 (1) | -68 to +60 (4) | -72 to +56 (4) |

Two comparisons reproduce a positive bound in both reciprocal orders.
With H_START closed, the in-page +16 offer delays the fetch beyond
START+400. With H_START open, the seam +112 offer delays the first
observed depth change. The actual offer and read brackets remain in
the raw packets.

| Comparison | First order (Count) | Reverse order (Count) |
| --- | ---: | ---: |
| Closed, in-page +16, fetch beyond START+400 | +8 to +113 | +10 to +114 |
| Open, seam +112, first depth | +5 to +277 | +5 to +276 |

| Observer | Draw later / earlier / bounded | Inert later / earlier / bounded |
| --- | ---: | ---: |
| first fetch | 0 / 0 / 48 | 0 / 0 / 44 |
| first color | 0 / 0 / 64 | 0 / 0 / 0 |
| first depth | 4 / 0 / 71 | 0 / 0 / 0 |
| last color | 12 / 5 / 59 | 0 / 0 / 0 |
| first past capacity | 8 / 0 / 64 | 0 / 0 / 76 |

All 64 successor END reads saw the accepted final address at their
first aperture, 803–835 Count after the first END. They provide
upper bounds for its public acceptance.

These counts use the sign of the whole interval. Inert pixel visits
supply unchanged words at their scheduled cuts.

The separate SP BUSY visit records the first state and brackets the
return to idle. The packet also keeps the final transfer cursor and
DMEM hashes.
A first-positive sample has an open lower bound. The tag reports the
first observed fetch beyond the plateau. The independent paint samples
and END acceptance do not specify an internal grant or FIFO credit clock.

The same build passed the original RDS1 scope, as well as both 1,316-row
cold Default and same-boot warm ALL batches. The original #1157
matched-END transfer traces passed separate checks in both batches.
The manual command and controller selector passed. Complete and
forced-incomplete optical packets matched their USB captures byte for byte.

## MCP1 matched-END color/depth placement

The [MCP1 scope](../rdp.md#mcp1-matched-end-color-and-depth-placement)
completed all 128 visits on each of two independent direct NTSC
SummerCart64 cold boots with an Expansion Pak and four neutral
controllers. Each of the 64 pairs per boot had intersecting RSP
release brackets and intersecting brackets at all 64 END offers.
Both boots reported IPL3 device IDs 00, 02, 04 and 06.

With SP parked, splitting color and depth between device IDs 02
and 04 reduced final END to raw MI.DP to 34,841–35,233 Count with
H_START closed and 47,299–47,588 with it open. Keeping the two
planes on one device gave 61,490–61,863 closed and 76,618–77,170
open. Moving both planes retained the broad timing contrast.
The command range and SP source remained on device 02.

The active-minus-parked contrast uses the measured pair at each
placement and source. For visible in-page DMA it was
+232,388…+234,734 Count at the original layout, +236,303…+236,869
with color alone moved, +246,771…+248,545 with depth alone moved,
and +234,121…+235,296 with both moved. The visible seam source
produced +249,825…+250,142, +256,956…+258,936,
+261,308…+262,749 and +256,104…+256,865 in those same layouts.
The NOP controls span −88…+152 across the two boots and VI settings.
Absolute parked service and signed active delay can move independently.

Both sealed reference engines passed all 128 functional visits.
On visible split-device layouts ares added
181,375–181,729 Count in-page and 198,242–198,480 over the seam.
The physical intervals are 236,303–248,545 and 256,956–262,749.
Mupen's visible split-device contrasts spanned −13…+13.
Each engine retained the complete guest packets with separate
terminal CURRENT, raw MI.DP, SP and pixel observations.
The marker read cadence bounds changes at the sampled words.

Scope ROM `d580f83906f551f4f26e5f9425f7f90db3d42199a4de0d4ec073f50821f24d6a`
indexes both cold packets, the exact binaries and the signed
paired comparisons. The sealed emulator reference lock was
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

The integrated cold Default and same-boot warm ALL both passed
all 1,318 rows with zero changed outcomes, failures or unexpected
skips. The original #1156 and #1157 timing verdicts passed both
batches, including the independent #1157 raw timing decoder.

## PPL1 paired color and depth publication

Two independent direct NTSC SummerCart64 cold boots passed all 984
visits each in reciprocal order. IPL3 listed devices 00, 02, 04 and 06.
The #1683 scope ROM SHA-256 digests are
`77080b1f38a4c0917041e80d5f89993f7d9630119838991a643472cab954aa5d`
and `f903ece5035e9ab1cf771580493f228d528699eff03a645af63626f0c6a4df90`.
All 984 reciprocal pairs shared parked VI, intersecting RI-to-END
intervals and intersecting observation intervals. RI-to-END brackets
spanned +98 to +134 CP0 Count. The command range was
`0x270000–0x2700c0` and both planes used the halfword load at
`0x801a60f4`.

Dry reads saw color `2223` and stored Z `fffc`. Drained reads saw
color `07c1` and stored Z `2000`. The Z-update-off control painted
`07c1` and retained stored Z `fffc`. Every settled control took
21 Count between its read timestamps at all watched addresses and
placements. This bracket includes the fixed timestamp scaffold.
Active reads can have different service latency while the RDP draws.

Each crossing is bounded by the opening of the last old read and the
closing of the first new read. The table subtracts the color interval
from the Z interval and gives the envelope across both boots. A
positive value means Z was visible later. Each result admits zero.

| Image placement | (16,18) | (32,18) | (16,19) |
| --- | ---: | ---: | ---: |
| Original, same device | −23…+44 | −16…+45 | −19…+48 |
| Color moved, split devices | −20…+37 | −20…+39 | −21…+40 |
| Depth moved, split devices | −20…+37 | −20…+40 | −21…+41 |
| Both moved, same device | −23…+44 | −17…+45 | −20…+48 |

Each boot captured 16 matched new-color/old-Z pairs and zero
old-color/new-Z pairs. For example, at (16,18) on the original
placement the +576 programmed age captured new color at
+580…603 Count and old Z at +580…608 Count. The measurements are
independent reads and their apertures overlap. They leave the
publication order unresolved. The raw comparisons retain the last
old and first new brackets for both planes at every point.

CURRENT reached END by the first +64 programmed age in every
placement. MI.DP was first sampled high at +2560 in the two
split-device arms and +3328 in the two same-device arms. Those
terminal samples are independent of the interior reads. The original
placement differed in raw STATUS bit `0x08` at ages 2688 and 3200
across the two boots. The settled surfaces, terminal checks and
sampled pixel results agreed.

The warm compact #1683 run passed 12 visits. The MCP1 #1156:09
holdout passed 128 visits on the same ROM. The repaired OVL1 #1682
compact and forward paths passed 14 and 951 visits, respectively.

## TPR1 fill primer after a tapered draw

The [TPR1 scope](../rdp.md#tpr1-fill-primer-after-a-tapered-draw)
passed all six reciprocal visits on each of two direct NTSC
SummerCart64 cold boots. The partial predecessor was at CURRENT
`270140` against END `271768` with STATUS `170`. The terminal
predecessor was at `271768` with STATUS `0e0` and raw MI.DP clear.
The parked control had drained through FullSync with CURRENT
`271770` and STATUS `080`.

| Predecessor | Primer CURRENT admission | First changed marker | Raw MI.DP |
| --- | ---: | ---: | ---: |
| Parked | by 85 | 102–196 | by 141 |
| Partial CURRENT | 128,176–128,971 | 136,751–137,562 | 136,780–137,518 |
| Terminal CURRENT, PIPE_BUSY | by 89 | 8,348–8,506 | 8,367–8,521 |

Count is relative to the fresh primer offer. A first-positive sample
may share the offer bracket. The late marker in the terminal arm
follows prompt CURRENT admission. The marker and MI.DP brackets can
overlap. All first and drained-repeat primers completed within the
old 400,000-Count aperture, which is telemetry. The independent
#1338-style target changed the expected ten color words, left depth
intact and reached terminal CURRENT and raw MI.DP on both boots.

Both sealed emulator stacks completed the six primary and six repeat
primer visits. On the partial-CURRENT arm, ares offered at CURRENT
`2701e0` and saw the marker at 105,491–105,583 Count. Mupen offered
at `270410` and saw it at 1,470–1,506 Count. These are different
predecessor cursor apertures from the console. At terminal CURRENT
the ares marker appeared at 6,447–6,539 Count. Mupen saw it within
43 Count. The ares RGBA4 target reached terminal CURRENT and raw
MI.DP with STATUS `0e0` and failed the completion check. Mupen
completed the target but left its color plane unchanged.

Scope ROM `c38838e7556ec87020e9f6e2cdb3d014957ed1dbf65a7eb31da858cd9838dcb2`
indexes the physical and native packets. The reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

Both integrated 1,318-row batches, direct cold Default and same-boot
warm ALL, passed with identical verdicts and no unexpected skips. The
legacy #1163 chronology checker passed both batches.

## SWZ1 paced SP writer under narrow interpenetrating draws

The [SWZ1 scope](../rdp.md#swz1-sparse-sp-writes-during-interpenetrating-draws)
passed all 20 visits on two independent direct NTSC SummerCart64
cold boots with an Expansion Pak and four neutral controllers.
Each boot had fifteen active-versus-parked pairs. Twelve pairs
per boot intersected at all 64 actual END offers. The remaining
pairs had at most one Count between any pair of write brackets.
All fast 176-byte draw pairs intersected at all 64 offers.

The guest verified 5,920 changed color and depth pixels with far
Z and 3,760 with mixed Z. The low coverage bits on 560 and 320
edge pixels respectively were retained in the exact surface
hashes. The NOP arms left both surfaces unchanged. Each fast,
slow and mixed train retired all 72, 36 and 108 descriptors,
respectively, with its copied words and guards intact.

The NOP visits kept the RSP active past DP. Their observed
release-to-SP-IRQ brackets were 77,519–77,541 Count fast,
75,820–75,846 slow and 79,751–79,773 mixed. The averages for
72 or 36 long writes are about 1,077, 2,106 and 1,108 Count
per long write, including the waits and the final retirement.
At the first post-DP snapshots the NOP arms had finished 62 fast
writes, 31 slow writes or 61 long writes, 20 short writes and
10 reads in mixed mode. The settled mixed train had 72 long
writes, 24 short writes and 12 reads.

| Visible split-device Z | Parked final END to raw MI.DP | Fast minus parked | Slow minus parked | Mixed train minus parked |
| --- | ---: | ---: | ---: | ---: |
| Far clear | 10,289–10,338 | +387…+451 | +198…+262 | +394…+480 |
| Mixed Z | 10,304–10,420 | +293…+409 | +78…+247 | +324…+455 |
| NOP | 375–399 | +41…+88 | −25…+23 | +33…+83 |

The intervals use matched pairs within each boot. The physical
same-device controls have complete separate results. For example,
parked mixed Z takes 11,207–11,233 Count on the same device, and
the fast contrast is +265…+314. These results measure the
synthetic narrow draw stream at the realized cadence.

Both sealed emulators completed all twenty visits with valid
surface, device and payload guards. In the visible split-device
mixed-Z arms, ares measured +242…+307 Count fast and
+414…+480 mixed. The Mupen intervals span zero in both arms.
The raw packets keep the actual common cuts, terminal CURRENT
and raw MI.DP separately.

The scope ROM
`d96263f11f55dc3124376c8e57992dbd31895c592c5aaec1108830937577e9be`
indexes both direct console packets and the native replays under
reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

The integrated 1,318-row cold Default and same-boot warm ALL
batches passed with identical verdicts and no unexpected skips.
The legacy #1156 timing result and the #1157 raw timing checker
passed both batches.

## CRP1 cached CPU pressure during mapped raster service

The [#1510 CRP1 scope](../rdp.md#crp1-cached-cpu-pressure-during-mapped-raster-service)
was captured twice on original NTSC Expansion Pak hardware with independent
direct SummerCart64 boots, four neutral controllers and the identified-read
receiver. Scope ROM SHA-256
`89d2f36277a5f1f388dfab06f497b81dd3164227a7ce62fe178ca261673c68c2`
identifies the qualification archive. The cold packet hashes are
`eabdc185dbaef9d554c56c1c50bc4611813d46251e8dc7d7f5dabeaa600cbc1b`
and `e23bd77e6b4d3f31c50de110a288182d19e3ecf8cee2e80076ce16905191bdb3`.
Each passed 160 functional visits. On each boot all 128 signed launch pairs
and 928 retained paired cursor cuts had intersecting measured ages.
The RI bank sample at launch agreed within 71 pairs per boot. The packet
keeps both RI samples and the full beam echo with each selected cut.

For the wide draw at the 48-Count setting, these are hulls of signed
treatment-minus-resident intervals paired within each boot, address
placement and visit. The first retained wide cursor cut showing a lag
in every treatment was at a scheduled +49,152 Count. The no-draw control
was already terminal at the first +1,536 cut in every arm, so its
transient timing remains below this scope's resolution.

| CPU traffic | Mid-list CURRENT | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: |
| I conflicts | +49,134…+52,239 | +110,576…+115,215 | +125,944…+130,568 |
| Clean D conflicts | +46,062…+49,168 | +105,969…+109,071 | +121,336…+124,424 |
| Dirty D conflicts | +56,815…+61,455 | +127,472…+132,110 | +145,912…+150,535 |
| Mixed | +73,710…+76,816 | +161,265…+167,439 | +185,848…+192,008 |

The 64-Count wide runs had smaller single-mode penalties. Mixed traffic
missed more scheduled slots and had similar terminal penalties at both
settings. Both CPU address placements preserved the wide delay. The
difference between their signed terminal penalties spanned zero in every
matched wide comparison. The archive includes the per-arm transfer counts
and the shorter tapered and narrow-Z results.

Both native stacks under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
completed all 160 visits with the console's render and backing guards.
Their wide effects were unresolved at the 1,536-Count sampling cadence.
Mupen used its sealed executable and plugins. The sealed ares frontend
reached its 1,100-field capture limit. Relinking only the frontend with
an 8,192-field limit recovered CRP1 with all 22 sealed link inputs.
The NZC3 native mailbox was byte-identical across the two ares frontends.

USB RUN and the named controller selection both passed all visits.
The controller rerun after #24 exported 153,672 bytes that matched all
570 optical chunks. A forced one-row failure exported the same 1,096-byte
mailbox over USB and optical, including its failure flag and partial row.

The unified candidate at `d98934d4` (ROM SHA-256
`4f0a5747b6539e5bdad089ea0dcc3e263ab5c86009c3028f60283c48d4ba28bd`)
passed both 1,318-row cold Default and warm ALL reports, with no
failures or unexpected skips in either.

## TPD1 mapped triangle startup, marginal service and drain

The [#1510 TPD1 scope](../rdp.md#tpd1-triangle-startup-sustained-service-and-drain)
qualified all 200 visits and all 100 launch-matched CURRENT/raw MI.DP
pairs on each of two direct NTSC Expansion Pak SC64 cold boots. Its
scope ROM SHA-256 is
`d803c02a8d9812d2a72b8b0608feadc702df3304287f843c2a171da235ff767a`.
The raw packets are
`547b786c395ab5901d3a5edf41c81ccf3604d58b299990015514743db000a1db`
and `6e41cc298b85f57c0176e49e39d7739f5a1ae500f99fb31719a626bfc4397bac`.

In the NOP-slot wide arm, terminal CURRENT was reached within the
first sample for one triangle and at +99…+212 Count for two triangles.
Raw MI.DP arrived at +42,530…+42,731 and +85,347…+85,545 Count,
respectively. The 16-draw terminal CURRENT was +589,539…+590,607
and raw MI.DP was +671,523…+672,394 Count. The beam progressed from
half-line 192 to 62 after terminal CURRENT and to 116 after raw MI.DP
in both reciprocal orders and both boots.

For a wholly resident texture and NOP slots, adding eight draws
from 8 to 16 increased the matched wide raw-MI interval by
+329,560…+330,919 Count, and the tapered interval by
+228,281…+228,967. Adding 48 all-pass Z-ramp draws after the
16-draw prefix increased it by +120,568…+120,775 Count. The paired
64-draw Z PipeSync arm added +1,527…+2,119 Count at raw MI.DP.
The 16-draw wide and tapered PipeSync contrasts both span zero,
as does the 16-draw reciprocal wide/taper order contrast.

Every disjoint 20×20 Z tile was verified with a far-clear word
of `0xfffc`. The mixed tile control retained its 160 near pixels
per tile and wrote the other 240. At 64 tiles its raw-MI difference
from the all-pass control spans zero on both boots. The aligned
16×25 and 40×10 repeated rectangles each touch 400 pixels. At
16 draws the taller shape adds +15,248…+15,471 Count at terminal
CURRENT and +17,177…+17,481 Count at raw MI.DP. Pitch 320 sets a
640-byte row stride. At the aligned left edge, 40-, 16- and 20-pixel
rows cover 10, 4 and 5 eight-byte words respectively. The 20×20
moving-edge parallelogram reaches 23 covered pixels in six words per
row. Its 16-draw timing overlaps the stationary 20×20 rectangle.
The NOP/PipeSync crossover uses the original wide and tapered 0E
shapes and the stationary 20×20 0F shape.

Mupen and Ares under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
matched all 200 command, color, depth and guard rows. At 16 wide
draws they reached raw MI.DP near +639k and +638k Count. The
64-draw Z-ramp IRQ was near +2.8k and +146.6k Count, versus +161k
on hardware. The Ares replay reused the CRP1 extended capture
frontend and the same sealed emulation objects.

USB RUN and the controller rerun after #24 each passed all 200
visits. The controller's 93,680-byte RAW packet matched 213 optical
chunks. A diagnostic ROM forced an early exit after one visit. Its
612-byte mailbox exported the same failure flag and partial row
over USB and optical.

The unified candidate `954b566b` (ROM SHA-256
`59d45e988da9f73971e79fd80b63a7766e6f7ed10bc02340f6fb6ca8f4da53d5`)
passed all 1,318 cold Default and 1,318 warm ALL rows, with zero
failures or unexpected skips in both batches.

## IFR1 isolated CPU response and reciprocal raster service

The [#1510 IFR1 scope](../rdp.md#ifr1-isolated-cpu-fills-during-mapped-raster-service)
qualified 160 functional visits and 120 launch-matched hit pairs on
each of two NTSC Expansion Pak direct SC64 cold boots. The exact
scope ROM SHA-256 is
`2b17ae5b2a42988ed93480a3b86062a418dd334bbf8d86fc6b7842bacf3e0833`.
The two RAW packet hashes are
`0442003f3e1dc9305931dc4a8f07316584958aabd0af92ec0283f76172777b04`
and `f1fde573dc1602189cb3cd40e7db355efa4f3f24fca7c8324bb4174469b386e6`.

The 32-slot trains kept all requested demands at both RDRAM
placements. All 384 paired sparse openings and all 384 paired
sparse VI echoes matched on each boot. The CPU column subtracts
the same visit's resident arm in each workload, then subtracts the
NOP result from the live result. The RDP
columns subtract the live resident arm and retain the full signed
endpoint interval.

| Traffic | Extra CPU Count during live draw | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: | ---: |
| 32 I misses | +44…+57 | −527…+140 | −394…+392 |
| 32 clean D misses | +23…+65 | −782…+1,039 | −648…+906 |
| 32 dirty D replacements | +26…+68 | −13…+1,036 | −138…+1,159 |

Seven of eight dirty-versus-resident intervals were positive at
terminal CURRENT and at raw MI.DP. The initial integration had
eight positive terminal intervals (+115…+1,038 Count). The second
integration had four. Dirty-versus-clean terminal intervals were
positive in six final pairs, negative in one, and included zero
in one. Most isolated requests changed the CPU bracket by only a
few Count, and their RDP
endpoint intervals span zero in the combined final captures. During a
live draw the short dirty pair took 25–29 Count for the first
access and 42–52 for the second. Its second gate follows the actual
first return by 12 Count. A raw opening bracket records the
resulting issue phase. The NOP control already has raw MI.DP
latched when its CPU requests run. CP0 interrupt delivery stays
disabled throughout both workloads.

Both native stacks under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
passed all 160 visits and matched the original-console command,
render and cache witnesses. Their 32-slot live-minus-NOP hit-adjusted
CPU totals were −2…0 Count, and every paired dirty-train
terminal interval includes zero. The ares replay used CRP1's
extended capture frontend with the same sealed emulation objects.

On the initial integration ROM, USB RUN and the named controller
rerun both passed. The complete 130,512-byte capture matched 565
optical chunks. A diagnostic early exit after one visit matched
its 652-byte USB and optical
mailboxes, including the failure flag and visit record.

The unified candidate `7c2e3930` (ROM SHA-256
`28c95aaa989e79e1f32433544cca540dd1a8e98323136d28495c83bdb6916cb1`)
passed all 1,318 cold Default and 1,318 warm ALL rows, including
#1022 and #1525, with no failures or unexpected skips. The
qualification comparisons retain the timing issues found in the
first two candidates and their same-lease main controls.

## TEB1 terminal END phase after long draws

Two direct SummerCart64 cold boots of the [TEB1 scope](../rdp.md#teb1-terminal-end-phase-after-long-draws)
passed all 48 visits and all 104 planned phase-matched comparisons
per boot. The test used the NTSC console with Expansion Pak.
The scope ROM SHA-256 is
`a9e2f3e5944361709492f4aa9cc9e48b46a2db9ea1268ff3407f38b49e007294`.
The RAW packet SHA-256 values are
`24a54a0fcc2bf8fbbe65ad4a51d98fb2f6e0b5d620ee0238c5944e85770045df`
and `8aa753304f865a18c75dff9d6fd314493b7ced61bc2fd27194f2cde6695cf3ce`.

| Comparison | Terminal CURRENT, Count | Raw MI.DP, Count |
| --- | ---: | ---: |
| END `0x6f0` minus `0x640` | +40,561…+41,356 | −8…+393 |
| One extra NOP at `0x640` | +40,562…+40,977 | −263…+263 |
| One extra NOP at `0x6e0` | +40,690…+41,228 | −262…+262 |
| One extra NOP at `0x6f0` | −524…+269 | −261…+136 |
| Same actual END `0x648`, extra NOP versus shifted base | −271…+142 | −519…+8 |
| Same actual END `0x6e8`, extra NOP versus shifted base | −397…+398 | −136…+390 |

At base END `0x640` and `0x6e0`, terminal CURRENT arrived at
44,035–44,307 Count. At base END `0x6f0`, a plateau with 16 unread
bytes lasted at least 40,564 Count on the first boot, and terminal
CURRENT arrived at 84,867–85,391 Count across the two boots. With
the extra NOP at `0x640`, the analogous plateau has eight unread
bytes. The terminal arrival in each individual visit was bracketed
within 145 Count. Raw MI.DP across the entire matrix arrived at
89,220–89,740 Count. The first terminal status sample was
`060` or `068` at `0x640` and `0e0` or `0e8` at
`0x6f0`. On the long nonterminal plateaus, all status reads
shared bits `0x160` and their unions were `0x168` or `0x1e8`.
The observations establish an address-sensitive
CURRENT edge in this workload with the same rendered 45,568 pixels.
Color and depth hashes were `2f5fec85` and `72c69dc5` in all 96
hardware visits.

The reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
The Ares reference reproduced the early and late groups. Its
`0x6f0` minus `0x640` terminal contrast was +39,795…+40,079
Count. Mupen64Plus returned −131…+131. Both completed all 48
functional visits and reported raw MI.DP within the same band across
the two placements on their respective stacks. The matched absolute
raw-MI brackets were still earlier than hardware. The packet keeps
the original read apertures and sampled status words.

The unified candidate `1fbdd8f4` (ROM SHA-256
`7c8b164c88e96c1ba7a06bece419323851f9c5f47dcb3c7944549a177d9000fb`)
completed all 1,318 rows in cold Default and warm ALL with zero
failures or unexpected skips. All 165 host tests passed.
The controller-selected run and USB RUN each passed all 48 visits.
The controller rerun's 168,848-byte packet matched over USB and 141
optical chunks.

## SZS1 short sloping depth service

Two independent direct SummerCart64 cold boots of the
[SZS1 scope](../rdp.md#szs1-short-sloping-depth-service) each completed
84 functional visits, 42 matched CURRENT/IRQ endpoint pairs and
44 matched signed contrasts. The NTSC console used an Expansion Pak,
the approved four-neutral-port receiver and the isolated EEPROM seed.
The scope ROM SHA-256 is
`abf5a9099e1f03621bcbdef04e2cbd1cee07a6ce94d61d31944fc2a3544af1fc`.
The two raw packet hashes are
`fb1441ed82e1957955fc6825459b2dcecd80ace1bc25a5a68573996341fa2918`
and `9958b336e79dd395d3ce6672cf133d5ae810aa8d6d113732c00a9bdf21692f58`.

The 4×6 taper, 4×6 rectangle and 1×6 rectangle each touched six
8-byte color words in six rows. They painted 16, 24 and six
pixels respectively. The 8×9 taper touched 14 words over nine
rows. At X+1 its 44 painted pixels spanned 17 words, compared to
14 at X+4. The +0x800 depth-plane control preserved the masks
and had a raw-MI contrast of −105…+199 Count.

| Comparisons with 32 draws | SC64 terminal CURRENT | SC64 raw MI.DP | Ares raw MI.DP |
| --- | ---: | ---: | ---: |
| 4×6 taper minus 4×6 matched-word rectangle | −590…−180 | −584…−376 | −1,260…−1,042 |
| 4×9 taper minus 4×6 taper | +5,652…+5,968 | +6,043…+6,437 | +6,130…+6,350 |
| 8×9 taper minus 4×9 taper | +464…+687 | +571…+872 | +1,235…+1,453 |
| 12×16 taper minus 12×9 taper | +13,808…+14,127 | +14,968…+15,273 | +16,595…+16,813 |
| 8×9 equal-depth repeats minus passing ramp | −5,294…−5,075 | −5,768…−5,371 | −108…+108 |
| 8×9 rejected minus passing ramp | −6,256…−6,032 | −6,727…−6,425 | −108…+108 |
| 8×9 disjoint tiles minus repeated tile | −591…−178 | −681…−377 | −108…+108 |

The fully covered 4×6 equal-depth rectangle retained the red first
shade at all 24 pixels. Its MI.DP interval was 3,832–4,039 Count
shorter than the matching passing train. The 8×9 equal-depth taper
retained 36 red-dominant pixels and had four green-dominant and four
even-hue pixels, with the same 44-pixel depth mask as the ramp.
The near-clear arm left the planes unpainted. The disjoint arm
painted 1,408 pixels across 448 words, 44 pixels in 14 words per
tile. The raw records preserve the 1/8/32 series and the independent
first and terminal brackets, including first polls that are already
at END.

Ares and Mupen64Plus under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
passed all 84 functional visits on the same ROM. Ares matched the
4-pixel row-increase contrast and overcharged both fixed-height
width increments. Its equal-depth, rejected and disjoint contrasts
span zero. Mupen64Plus also returned intervals spanning zero for
the geometry, depth and placement contrasts.

The unified candidate `4a471c51` (ROM SHA-256
`a7371c22a85fdca048a295268e8eebd34c3b715645afd49fab3b2227dcd41378`)
completed 1,318 cold Default rows and 1,318 warm ALL rows with
zero failures or unexpected skips. All 165 host tests passed.
The cold #534 first bracket was 80,062–80,079 Count against a
lower bound of 80,066. That row uses its documented observation
result for an overlapping boundary. The warm bracket was fully
in range at 80,095–80,112 Count and produced a timing verdict.
The controller-selected rerun and USB RUN each completed all 84
visits. The controller rerun's 45,788-byte packet matched USB
over 98 optical chunks.

## DFC1 dense CPU fills with and without rasterization

Two independent direct SummerCart64 NTSC Expansion Pak cold boots
completed all 80 functional visits of
[DFC1](../rdp.md#dfc1-dense-cpu-fills-with-settled-scanout), with
64 requests per visit. All 96 reciprocal comparisons per boot had
intersecting initial END and CPU opening apertures. The exact scope ROM
SHA-256 is
`1e890e4a182ef8d53bda24086a51d3f503e8c676cc7aeb6f20ddfb48e7642975`.
The raw packet hashes are
`4563c0b2f74f3bc1484e6ccfe5454d5609ca0bf00b801ba7323162ca324ab47c`
and `213fdef20c16d18a3519c0cfab28570b342e2929339e433bdfbc6cc01ff6631b`.

At a 48-Count cadence the closed-H_START NOP I-miss peak is
86–90 Count, at zero-based slot 47 and beam-edge age 2,967–3,000
Count. The register summary in the no-trace-store control still
peaks at 77–86 Count. At 64 Count the closed NOP peak is 38–42
with no full-period overruns. With H_START open at 48 Count,
wide-minus-NOP adds 202–288 Count to the traced I-miss train and
165–269 to the summed access brackets. The same elapsed contrast is
184–226 Count in the no-trace-store controls. At 64 Count the traced
contrast is +2 to +7 elapsed, with +108 to +174 in the access sums.
The raw data preserve actual opening gaps and later phase intersections.

Both selected stacks under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
completed all 80 functional visits. Their 48-Count I-miss maxima
are 26–29 Count, with zero full-period late openings and zero
elapsed wide-minus-NOP contrast at open H_START. The packets retain
settled plane guards and independent post-train CURRENT and raw MI.DP.

The unified candidate `6090058b` (ROM SHA-256
`9b90110edb0e3cf73b388cff4edba0e3ea19077a0242ea3d30cca22e2ecd32bb`)
completed 1,318 cold Default and 1,318 warm ALL rows with no failures,
unexpected skips or changed verdicts. All 165 host tests passed.

## SPX1 quiet primitive, span and pixel costs

Two direct NTSC SummerCart64 Expansion Pak cold boots passed all 482
visits of the [SPX1 selector](../rdp.md#quiet-primitive-span-and-pixel-costs).
The exact scoped ROM SHA-256 is
`00eae45976bde86eb6ca400f2901b9d2cea2bc4ddaeaacc043b114155f896833`.
The raw packet hashes are
`ff02a6fc60a3a5ef02117a43bb37e05acb75573d13e8ad88c475d7402e542401`
and `61e8854fcfd9a634341451e617cef4af0548968711bb25dcb07a6124f6b5e55f`.

With VI stopped, the 12-group Cause.IP2 contrasts are +1,405…+1,603
Count for 4×32 minus equal-area 8×16, and −388…−125 for four 8×4
primitives minus one 8×16 at the same total spans and color words.
The X+1 control spans zero and the 2 KiB seam control is −323…−124.
The pixel fit includes the held-out X+1 contrast, while the word fit
overpredicts that case by at least 23 Count per extra group across the
four reciprocal fittings. Both fits miss the faster page-seam case.
These are external elapsed-time fits for the quiet mapped slot setup.

At fixed 32×16, enabling image reads with Z disabled adds
+6,204…+6,403 Count. Far compare adds +8,957…+9,093 over depth disabled,
and writes add +4,030…+4,226 over compare-only. Near rejection retains
a zero-spanning write contrast. With compare-only, alternating
accepted rows add +702…+963 Count over clustered rows of equal
accepted count. Image reads plus far compare/update have a
+1,467…+1,862 Count interaction in the signed comparison.

The two 0E image-read and two exact-mode `00442478` 0F widths retain
individual entry, middle, far and second-row qword samples in separate
visits. Each console boot sees 86 settled and 74 clear words during
the selected cuts. The 128-wide 0F second-row entry becomes visible at
+575…+927 Count. Both native stacks agree on every surface hash and
complete all functional visits. Ares reads all 160 timed words clear
and Mupen reads all 160 settled. Ares passes the timing direction checks
and Mupen has a −69 Count timing result. The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

TNZ1 and TEW4 retain the textured scanout and right-edge comparisons.
MCP1 retains the independent scanout and active/parked SP placements.
RFS1 retains the original `00552078` first-span width comparison.

The unified candidate `cf12ae68` (ROM SHA-256
`d5760422ed508677912c85f953dfbceb8b71d140d61534c157e29c3326f1544d`)
completed all 1,318 rows in cold Default and warm ALL with zero failures,
unexpected skips or changed verdicts. All 165 host tests passed.

## DSW1 aligned depth span-width transition

The direct SC64 scope
`4baef3fed5c94905a7edc42a3c744ceaa2e91037bec07d38883eb98b4733d0ae`
completes 148 functional visits per independent cold boot. The
pinned Ares and Mupen replays preserve all 148 visits, command
hashes and surface witnesses. Every endpoint pair shares its
realized launch bracket in all four packets.

At nine rows and sixteen draws, across the physical placements,
the 3-to-4-qword increment adds +4,891…+5,288 Count at raw
MI.DP for the passing ramp and +5,080…+5,385 with near-clear
rejection. The next width increment adds +2,008…+2,407
Count passing and −8…+296 rejected. The five-qword
placement shifts span zero at both terminal observations.
Selected Ares's original-placement 3-to-4 passing increment
is +1,045…+1,261 Count, close to its own 4-to-5 increment
of +1,139…+1,355. Selected Mupen spans zero at both widths.

Alternating rejected rows reduce the painted taper from 24
color qwords to 14 and save 1,530–1,833 Count at raw MI.DP.
The two orders of the disjoint three- and four-word tiles
keep 504 color qwords, 144 spans, the same per-tile masks and
the same logical-order triangle hash. Interleaving offers 36
more covered words in the first half, which is observed
274–495 Count later at the mid-list CURRENT tap. The matched
terminal differences span zero at CURRENT and raw MI.DP.

In the first hardware scout the color-only +32-byte shift
stalled before terminal CURRENT. The qualified matrix moves
the color-only control by one aligned 2 KiB page. It retains the
stalled scout separately.

The full direct-boot candidate passes 1,318 rows in cold Default
and 1,318 in same-boot warm ALL, with zero changed outcomes.
All 165 host tests pass.

[Fixture and decoder](../rdp.md#dsw1-aligned-depth-span-widths)

## HVR1 horizontal VI refill phase

The on-demand #1510:29 control uses the fixed clean D-cache demand
at `0x422800` and DFC1's half-line 192 RGBA16 geometry. The DPC
stays drained and SP halted. Five video conditions compare closed
H_START, the unshifted window, both edges moved by 16 and 32, and a
16-byte VI_ORIGIN shift at the original H_START. A matched resident
load accompanies each cold load at 17 positions, with forward and
reverse visits. The guest exports both edge brackets, raw Count,
tags, data, VI readbacks and endpoint RI and other device state.

Two independent original-console NTSC Expansion Pak direct-SummerCart64
boots each completed all 340 records with zero flags. The resident
span was 2 Count and the closed refill span 22–23 Count. The unshifted
phase-matched excess above closed peaked at +22 and +24 Count. The
+5 Count and larger cluster was at programmed ages 1256, 1264 and 1272
in both unshifted and origin-shifted visits. The corresponding H_START
+16 cluster was at 1200, 1208 and 1216, and H_START +32 at 1208, 1216
and 1232. The 29–32 Count edge brackets bound the uncertainty.
The selected ares and Mupen replays retained the functional guards.
Their open-minus-closed excess was respectively +2…+3 and −1…+1 Count.

The scope ROM SHA-256 was
`d1d2643908184ce43ea76373119fb4a8e12584ae058ac0dae5820cc76b666954`.
The archive retains the exact emulator identities, both raw packets,
and all signed comparisons. The unselected candidate was `c224c856`
on main `39aea73f`, built with libdragon `e356bf3f56f7` and no exclusions.
Its ROM SHA-256 was
`deb38d041c0d50b3968e6cb97508adf35c1d9d1408a41c747cd2fa4bfb6128bf`.

The 165 host tests passed. Both cold Default and same-boot warm ALL
completed 1,318 rows with zero failures, unexpected skips or outcome
changes. Controller selection and USB RAW produced complete packets.
An independently decoded optical export matched the controller run's
91,196 USB bytes, including its capture identity. The forced-incomplete
control also matched all 408 mailbox bytes.

## PTP1 populated 0E tile pairs

The #1510:30 scope crosses 4 and 12 adjacent 80×20 patches with
degenerate pairs and masked 3,200-byte DXT-103 uploads. It uses one
mapped offer, idle AI, halted SP, an aligned pitch-320 RGBA16 color
image, and the no-Z `EF882C3F 00552048` mode. Terminal CURRENT and
raw MI.DP use independent warmed polling visits. Two early CURRENT
taps and endpoint DPC_TMEM are retained with the functional witnesses.

Both cold direct SummerCart64 NTSC Expansion Pak boots completed all
144 visits with zero flags. Visible 12-pair populated uploads reached
terminal CURRENT in 58,085–58,387 Count and raw MI.DP in 61,924–62,029.
The signed upload/draw interaction with visible scanout was
−123…+603 Count at terminal CURRENT and −206…+401 at raw MI.DP.
With a blank-start offer it was +742…+1,273 and +845…+1,265.
The visible uploaded arm was 3,540–3,950 Count early in selected ares
at terminal CURRENT and 3,070–3,471 early in selected Mupen. Both
native stacks preserved the job hashes and color witnesses across
all 288 phase intersections with the two console boots.

The scope ROM SHA-256 is
`f2dfb22c7f5d0803fe37dc4a5cf4b1151ae003954ec1af2186f731106c9d3f5a`.
The unselected ROM SHA-256 is
`03681fb455ac26db4603e2ceacc4fc16229384a413dac78f67b5bdc72cb6a861`.
It was built at `6c1024fe` on main `647412fe` with pinned
libdragon `e356bf3f56f7` and no test exclusions. The archive retains the
raw packets and signed comparisons with the locked native components.

Cold Default and same-boot warm ALL each completed 1,318 rows with
zero failures, unexpected skips, or changed outcomes. All 165 host
tests passed. The controller-selected 46,168-byte optical packet
matched RAW over USB. The 472-byte forced-incomplete mailbox
also matched the USB copy, including its failure verdict.
The existing LBC1 profile completed on the integrated candidate.

## LPO1 RGBA16 LoadBlock page offsets

The #1510:31 scope issues one or sixteen 13-qword groups containing
width-one RGBA16 LoadBlocks with DXT 256 and no draws. It crosses
offsets `0x1C0`, `0x1C8`, `0x0C8` and `0x3C8` in the same
source page with H_START closed and visible. All lists have one
mapped END and their matched masks replace the LoadSync and LoadBlock
slots. Sparse CURRENT, terminal CURRENT and raw MI.DP use separate
warmed visits. The timing grade uses the sparse visit's TMEM counter.

Two independent NTSC Expansion Pak direct SummerCart64 boots passed
all 192 records and the TMEM timing grade. With H_START closed, a
single aligned load uses 820 TMEM ticks, and each of the three +8-phase
starts uses 832. The sixteen-group `0x1C8` versus `0x1C0` difference
is +172…+186 ticks closed and +248…+302 visible. For the closed
`0x1C8` repeated list the upload-minus-mask effect is
+9,875…+10,094 Count at terminal CURRENT and +11,415…+11,625 at raw
MI.DP. Both sealed engines retain the functional guards and expose
zero TMEM ticks at all three +8-phase starts. Mupen still shows
endpoint service at `0x0C8` and `0x3C8`.

The scope ROM SHA-256 is
`bd051067f67de7895b10f14903ac6f6881f3b048830d5d6987341bb66e8e447d`.
The candidate ROM SHA-256 is
`d6cd8fabce3f3cfc9ce7aaeff558cb939504785edd047bb3b2abd42ddb57b882`.
It was built at `22493c0d` on main `1ea55cef` with libdragon
`e356bf3f56f7` and no test exclusions. The archive keeps the scout
that established the timing bands, both raw packets and exact native
components with the phase-matched results.

Cold Default and same-boot warm ALL each completed 1,318 rows with
zero failures, unexpected skips or changed outcomes. All 165 host tests
passed. The controller-selected 59,976-byte optical packet matched RAW
over USB. The 448-byte forced-incomplete mailbox also matched the USB
copy, including its failure verdict. The original LBC1 profile completed
through USB on the integrated candidate.

## SCA1 sustained RSP DMA with CPU and raster

The [#1510:32 scope](../rdp.md#sca1-sustained-rsp-dma-with-cpu-and-raster-traffic)
runs 320 interleaved incoming and outgoing SP descriptors with a matched
warm, clean-refill or dirty-victim CPU loop and independently parked
or live mapped textured-depth work. A local RSP arm leaves DMA disabled.
DPC CURRENT at SP completion, terminal CURRENT and raw MI.DP are
recorded separately under visible NTSC scanout.

Both direct SummerCart64 cold boots with an Expansion Pak passed all
26 reciprocal visits. Live raster added +2,185…+2,439 Count to the
warm RSP stream. Clean CPU refills added +7,577…+8,254 Count to SP
completion with RDP parked and +6,855…+8,382 Count with it live.
In the live arm the same clean-refill treatment added
+11,617…+12,681 Count to terminal CURRENT and +11,625…+12,175 Count
to raw MI.DP. Across reciprocal visits, dirty-minus-clean included zero
at the one-store-per-eight-load cadence. The two native references
preserved all functional witnesses. Selected ares gave −58…+195 Count
for clean-minus-warm SP completion with live raster. Selected Mupen
gave +11,477…+11,702 Count, and the warm terminal CURRENT and raw
MI.DP samples were complete at their first endpoint polls.

Scope ROM SHA-256
`d5ae20467e5704cfd7bf48968d49097596f5d6b264491a6fcd2a00ccd72077af`.
Full candidate ROM SHA-256
`e8f2d98bbae185fa46a3bd49ac7f04d3d10fc7c9bb6c53d9a43a1f09cae86c2a`.
Both were built at `d3f2afa6` on main `b229abf7` with libdragon
`e356bf3f56f7` and no test exclusions. The raw packets, signed
comparisons, exact binaries, and input pins are kept with the scope ROM.

Cold Default and same-boot warm ALL each completed 1,318 rows, with
zero failures, unexpected skips or changed outcomes. All 165 host tests
passed. The controller-selected 8,856-byte payload and forced-incomplete
520-byte mailbox matched their respective USB captures optically.
The prior LoadBlock page-offset scope passed independently on the
same integrated candidate.

## SDC1 sustained SP descriptor contention

The [#1510:33 scope](../rdp.md#sdc1-sustained-sp-descriptor-contention)
uses scope ROM
`d8e66cac0df2f5b0fae82843234f7e2b58a22a582179b2d18ec019f027e66b7c` from candidate ROM
`922661d9f9625b29dcac99680020d16c1fd064d3a611029574559726a57ebb6e` at source revision `4174572`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots passed all 20 visits each.
Their raw packet hashes are
`878c0ef4895f8b6cb98367123979640484619707f863f4834c03a18156cc4114` and
`441c47b7f032b8b6a93f9fa3b2f41ab6c79b2339a49c1f9e14e11738464e02fd`.

The warm CPU and parked DPC leave 2,175…2,193 Count for
the local RSP loop, 5,626…5,731 for 320-byte reads,
2,842…2,875 for 8-byte writes, 3,929…4,005
for 176-byte writes, and 4,089…4,122 for the 88+88
writes. The matched clean-minus-warm differences are -125…+99,
+2,034…+2,410, +557…+814, +1,533…+2,041 and
+648…+1,023 Count respectively. Each visit transfers 64
groups under the same eight-load CPU loop.

With equal bytes and page geometry, splitting the 176-byte transfer
changes warm completion by +84…+178 Count and clean completion by
-1,076…-431. The split-minus-single contention contrast is
-1,254…-515 Count. The split adds one offer and one BUSY wait
per group, so those two effects share this comparison.

Both selected sealed engines pass the 20 functional visits. The
selected ares warm split-minus-single contrast is -888…-852 Count.
On the selected Mupen stack, the local clean-minus-warm difference
is already +3,289…+3,513 Count, and subtracting that local difference
from the 320-byte read contrast gives -225…+225. The recorded
intervals use each stack's own Count and launch brackets. These
native captures use the project-selected reference lock below.

Cold Default and warm ALL each completed 1,318 rows with zero
unexpected outcomes or verdict changes. The 26-visit SCA1 scope
also passed on the same candidate. The controller, USB and optical
exports agreed on the complete 6,428-byte packet. The deliberate
one-visit cold export matched all 488 mailbox bytes. Host tests
completed 165 cases with four optional scanner-dependent skips.

The exact reference lock is
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`. The addressed handoff SHA-256 is
`a8b1af23d2fe4d3500d844bc3f8350da7de137680876b165a41b9d2d3be9845f`. The ROM, raw captures and signed comparisons are under
`Accu64Validation/runs/d8e66cac0df2f5b0fae82843234f7e2b58a22a582179b2d18ec019f027e66b7c/`.

## SDC2 SP write parcel drain

The [#1510:36 scope](../rdp.md#sdc2-sp-write-parcel-drain) uses scope ROM
`cdc8d7a5a919f6c6de43549129904433c41fb288682df959ba0d3fec3e37e1d0` from candidate ROM
`ad7101a2a10b7c082cddd7aefeb5e2256a92d8dd3c61cc4771224ba6e8ceddeb` at source revision `f698f6e`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 80 visits each.
Their raw packet SHA-256 values are
`5194d8bc9e4fc9125259f7ceafed9cb185cdde7b8819c8cb277bdf5ce33a29e4` and
`f36db0c7d75fb2651aa70a5573e3b3683feec77e07881e004d28c169276a1a67`.

With a warm CPU, a 136-byte write takes +244…+308
Count longer than a 128-byte write across 64 groups with H_START
closed, and +301…+453 Count longer with scanout visible.
Ares gives -19…+19 and
-19…+19 Count respectively.
Mupen's warm comparisons also span zero.

Every console group in the queued treatment reports DMA_FULL at
the instruction after the successor offer. Ares also reports FULL
in all 64 groups of every queued visit. Mupen reports zero even
though the settled payload matches. Both sealed engines pass all
80 functional visits, and all 80 opening brackets overlap each
console boot.

After subtracting the matched inert wait costs, the signed warm
queued-minus-serial difference is -1,051…-964
Count with H_START closed and -1,008…-921
Count with visible scanout. With clean CPU misses the
adjusted difference is -458…+374 Count closed
and -1,363…-521 visible. These intervals
include the RSP program through BREAK. The destination bytes are
checked after completion, leaving the individual publication edges open.
CPU progress remains a separate count of loads issued before completion.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The 26-visit SCA1 and
20-visit SDC1 scopes also pass on the same candidate. The controller,
USB and optical exports agree on the complete 26,348-byte packet.
The deliberate one-visit cold export matches all 500 mailbox bytes.
Host tests run 165 cases with 4 optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `ad2be1d5a152b2d256a991b9f19f1705baf3eb3c9d89ef9b50a7398c2f06d6c8`.
The ROM, raw captures and signed comparisons are under
`Accu64Validation/runs/cdc8d7a5a919f6c6de43549129904433c41fb288682df959ba0d3fec3e37e1d0/`.

## NCC1 no-Z color and command credit

The [NCC1 #1510:34 profile](../rdp.md#ncc1-no-z-color-and-command-credit)
uses scope ROM `f7df72d74cb6f95321965c2b6bd6d5d3805d3d9fce65382f5a087752665b6c0e` from candidate ROM
`7a48d9a689649bbb94e7eabc6c28442685ddc561779471c95a03bbea1ee4523f` at source revision `fbfca31`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 720 visits each.
Their raw packet SHA-256 values are
`0e76236a224f9ffabc45b1d4765aa12348e20a50cf565f6c471c021d0854d692` and
`db794c1d52bbbee12db64bd425b6a94e80705685a481a1245062c08f55863108`.

Across the two boots, one leading qword changes the held
CURRENT from +400 to +480 bytes. First post-fill crossing times
overlap within each VI setting for the two command placements.
The early, middle-left, middle-right, and late color words all
change before that crossing on hardware. Comparing each late word
with its phase-matched cursor-only visit puts color ahead by
192…688 Count with H_START closed and 358…752 with H_START open.
The middle-row windows can overlap, leaving the order of those two
words unresolved. The second and third crossings bracket
14,306…14,418 and 17,378…17,490 Count with H_START closed,
and 15,938…16,145 and 19,490…19,603 with H_START open.
All four placement and VI combinations settle to the same surface
hash. The seed-relative crossings are CPU-visible CURRENT thresholds.

Ares preserves the +400/+480 fill frontier. Its first crossing minus
late color interval is -278…+109 Count, which includes zero. Mupen
shows +456/+464 at the seed and publishes all four color witnesses
by the earliest cut at +101 Count. Both engines pass all 720
functional visits. The selected ares packet frontend stops at
1,100 fields before NCC1 can export. Its NCC1 replay uses a private
copy with the host loop bound raised to 4,400. The PTP1 packet from
that copy matches the original sealed capture byte for byte.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The original 144-visit PTP1
scope passes on the same candidate. The controller and USB paths
export 98,040 bytes. The complete optical packet and the
deliberately incomplete 320-byte cold mailbox both
match USB byte for byte. Host tests run 165 cases with four optional
scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `4c44be452dcec578190a0a9f0952d62e2f7fa2f4f2415591ce16525e2c4d17fd`.
The raw captures and signed comparisons are under
`Accu64Validation/runs/f7df72d74cb6f95321965c2b6bd6d5d3805d3d9fce65382f5a087752665b6c0e/`.

## LPR1 RGBA16 LoadBlock recurrence

The [LPR1 #1510:35 profile](../rdp.md#lpr1-rgba16-loadblock-recurrence)
uses scope ROM `a3b8001b036ece0d9d490861a6eecc098abb1a4b94da0e649d89396207f6318c` from candidate ROM
`d788b5bfb3651d245bb3baa3a3f30322aa50a7f07225d6d4fe71c0da71fae4ae` at source revision `0a15500`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 168 visits each.
Their raw packet SHA-256 values are
`d0a19affac498d3bd21582fd4b52fb8432efb4357bf7afe8012e766fb5516c53` and
`898723a80b3f79559ab8e37634af681e61cee0b756bfba1bb558faf231b2354e`.

Single-load sparse TMEM deltas are 820 ticks at `0x1c0` and
832 at `0x1c8` at both gates. Two adjacent loads have zero
excess in all four phase/source cohorts. At `0x1c0`, four
adjacent loads add 66…70 ticks at the +224 gate and zero at
+736, where the eight-load excess is 166…232. Sixteen loads
add 368…370 ticks at +224 and 306…320 at +736. At `0x1c8`
the four-adjacent excess is 70…80 and 66…80 ticks at the
two gates respectively.

Four spaced loads at `0x1c0` add 28…32 TMEM ticks over four
adjacent loads at the early gate and 164 at the later gate.
Their terminal CURRENT arrives 561…782 Count sooner, while the
raw MI.DP contrast includes zero. The staggered placement changes
when real loads meet the same command and scanline schedule. The
measured excess depends on spacing and launch age. In the
aligned four-load comparisons, each boot has identical RI endpoints
at both gates. Cold A reads `007e3634 → 007f3634` and cold B
reads `007f3634 → 007e3634`. Those snapshots leave the intervening
refresh edges unresolved.

Both selected sealed engines pass all 168 visits and report zero
excess and zero spacing interaction in the sparse TMEM counter at
both source offsets. Their single aligned load counts 822 ticks.
At the shifted start their TMEM counter stays zero even for the
active load schedules.

Cold Default and warm ALL each complete 1,318 rows with
zero unexpected outcomes or verdict changes. The original 192-visit LPO1
scope passes on the same candidate. The controller and USB paths export
53,836 bytes. Both the complete optical packet and the deliberately
incomplete 460-byte cold mailbox match USB byte for byte.
Host tests run 165 cases with four optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `62406f94c9b48f66a97eba6c9c31147841feda32b37fdfd28b7a4c37412cdd09`.
The raw captures and signed comparisons are under
`Accu64Validation/runs/a3b8001b036ece0d9d490861a6eecc098abb1a4b94da0e649d89396207f6318c/`.

## LTS1 LoadSync service

The [#1510:37 scope](../rdp.md#lts1-loadsync-service) uses scope ROM
`853587ef8165431658853d2153f4d0094e622300a7c4f5a2954df88f6116d87c` from candidate ROM
`4ec8e13b3c7004682bbd0f3ddb698866579680ca3958b3960a0692362d241f57` at source revision `feb8fea`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 120 visits each.
Their raw packet SHA-256 values are
`2279aa2783f1f33675f62141379eeb0708a27d9900f68ceac01694430394fd2d` and
`1b2425e7b15d6aa92ca8f506d2c317c080326f8ab1fcc885dcce650a83991f76`.

Sixteen LoadSync-only groups add +84…+304 Count to
terminal CURRENT and +183…+393 Count to raw MI.DP across
both cold boots and gates. The +768 sparse CURRENT is
-312 bytes relative to the all-masked list,
with +0 sparse TMEM ticks. Both sealed engines report zero
sparse CURRENT and TMEM changes for this comparison. Their signed
terminal and raw MI.DP brackets include zero.

Adding 16 LoadBlock commands to that LoadSync list leaves
+810.00…+1,039.00 Count at +224 and +569.50…+884.00 Count at +736 after
subtracting three quarters of the sparse TMEM difference. Both
emulators' residual bands include zero. In the four-group short-END
control, the corresponding physical residual stays positive at
+71.50…+375.50 and +122.00…+331.00 Count. Ending after
four active groups changes the sparse TMEM count by only -2…+4
ticks relative to the full offer with the same four active groups.

The converted counter difference and MI.DP come from independent
visits at intersecting launch brackets. Their difference therefore
localizes the missing time outside this counter comparison while
leaving individual setup and retirement delays unresolved.
All 120 functional visits and launch comparisons pass on each
sealed engine. The 48 matching full-list witnesses retain LPR1's
command, group and backing hashes at their original addresses.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The original LPO1 and LPR1
controls pass. The controller, USB and optical exports agree on the
38,476-byte packet. The deliberate one-visit cold export matches
all 460 mailbox bytes. Host tests run 165 cases with 4
optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `ecd3d084ba4335a5639b5520b164caed79c8ff7535501ca436e34c164922bcbb`.
The ROM, packets and signed comparisons are under
`Accu64Validation/runs/853587ef8165431658853d2153f4d0094e622300a7c4f5a2954df88f6116d87c/`.

## NCT1 no-Z tall successor credit

The [#1510:38 scope](../rdp.md#nct1-no-z-tall-successor-credit) uses scope ROM
`9309209e9f0498fd66aa1b5fd7408f40997ad5c7d06f1e856468388b61fae827` from candidate ROM
`cf8d5d4ffdb305ffdb140cd3a21b432a03200eece044ec4e66e75bebc1fc9c55` at source revision `3ecf1cd`
with libdragon `e356bf3f56f7`. Two independent 30-second-off direct
SummerCart64 NTSC Expansion Pak boots pass all 408 visits each.
Their raw packet SHA-256 values are
`d4c6afcc89c10bdd0b3265a5d126cdd3c40c55ee0d1be3df803cbcff510a352c` and
`09685d5e6d8c2f0f882ced45cd769ca12d1053f959f6721a07fbaa4dbf31b657`.

With H_START closed, tall minus wide on the console is
+1,509…+2,143 Count for crossing 1 to 2 and
+1,796…+2,236 for crossing 2 to 3. With H_START open those
differences are +1,797…+2,334 and +1,892…+2,526 Count.
Sheared minus tall adds +65…+514 and +350…+797
Count closed, and +62…+602 and +357…+990
open. Both reference engines produce smaller tall-minus-wide
contrasts. Their shear intervals include zero.

The wide, tall and sheared successors cover 40/128/127 nonempty
rows, 1,640/1,676/1,696 changed pixels and 820/872/908 color
words apiece. The matched destination lanes keep the color base,
pitch, first triangle and measured offer fixed. The extra words
in the sheared arm leave the contributions from address order
and covered-word service unresolved. The late color observations
remain independent of the three CURRENT polling visits.

Both references pass the functional guards in all 408 visits.
Ares uses the archived host-only 4,400-field packet loop after the
selected frontend stops at its 1,100-field limit. Its existing
PTP1 packet control matches the sealed frontend. Mupen's filled
cursor is +456 bytes, compared with +400 on ares and both consoles.
Shape contrasts pair the same actual seed and intersecting launch
brackets within each stack.

Cold Default and warm ALL each complete 1,318 rows with zero
unexpected outcomes or verdict changes. The original PTP1 and NCC1
controls pass on this candidate. The controller, USB and optical
exports agree on the complete 57,436-byte packet. The deliberate
one-visit cold export matches all 520 mailbox bytes. Host tests run
165 cases with 4 optional scanner-dependent skips.

Exact reference lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addressed request SHA-256 `5ef28148298c5d6fb2775c2b55c0b140658128f28065a20428ac9ee202aacb2e`.
The ROM, packets and signed comparisons are under
`Accu64Validation/runs/9309209e9f0498fd66aa1b5fd7408f40997ad5c7d06f1e856468388b61fae827/`.

## NCH1 no-Z successor horizontal phase

The two independent direct SummerCart64 boots of scoped cartridge
`a106c62fc0e9e8fe4a018c0984de6ef53df418aa41b757f3c03afd6fdb6982cb`
each completed 240 visits with all guards. Selected ares and Mupen also
completed all 240 visits under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Addresses, beam and RI snapshots, DPC and MI readings, Count bounds and
the settled footprint are retained per raw packet. The passing guest
verdict covers the guards. Phase timing remains diagnostic.

The signed intervals below span both console boots. Within each boot,
comparisons use the same frontier seed and intersecting launch windows
within the same reciprocal visit.

| H_START and change | Crossing 1→2 (Count) | Crossing 2→3 (Count) | Terminal CURRENT (Count) |
|---|---:|---:|---:|
| Closed, 25 pixels, swap byte phases 0/32 to 32/0 | +255 to +701 | −701 to −258 | −110 to +113 |
| Closed, 33 pixels, swap byte phases 0/32 to 32/0 | +259 to +893 | −890 to −355 | −111 to +109 |
| Closed, 25 pixels, same-phase 0/0 to 32/32 | +259 to +702 | +260 to +792 | +1,042 to +1,262 |
| Open, 25 pixels, swap byte phases 0/32 to 32/0 | +356 to +896 | −894 to −358 | −204 to +112 |

All captures agree on the per-row coverage and hashes at each placement.
The 25-pixel successors each paint 1,676 pixels in 470 aligned 8-byte
units. The 33-pixel successors each paint 2,192 pixels in 596 aligned
8-byte units. With the 25-pixel geometry, shifting four pixels from the
original closed arm keeps the second successor at 128 covered 64-byte
units while the third goes from 175 to 195. The first crossing interval
still changes by +64 to +509 Count. The cleared surface measures settled
coverage. These counts cannot identify internal RDP requests or prove
that a crossing measures the second successor in isolation.

Both reference engines' fixed-width phase-swap intervals include zero.
Mupen starts at +456 bytes while ares and both consoles start at +400
bytes, so its independent polls cross different absolute cursor
positions. The archive reports the absolute thresholds and terminal
CURRENT and raw MI.DP separately.

The sampler runs at the same cached address `0x801a8000` with the
same instruction words as NCT1. The cold Default and warm ALL captures
each cover 1,318 rows with no outcomes changed from the qualified main base.

## SWD1 SP write drain and cursor

Two independent NTSC Expansion Pak direct SummerCart64 boots of
`b4a5e6231441fd18b52fa48bde0fddc5740fe6a84bbd57140d160241857b3871`
each completed 1,094 visits with all data, beam, RI, cursor, and IRQ guards.
The warmed CPU sampler runs at `0x801ea000`. The resident RSP worker
starts at IMEM `0x500`, with WR_LEN at `0x5f0` and BREAK at `0x780`.
H_START stays zero. The timed release follows the 190→192 transition.

The ranges below describe the actual CPU read brackets. Ages are
programmed Count offsets relative to release. Cursor and backing samples
use different visits. An early cursor can be the previous descriptor's
terminal value. The recorded pre-release cursor and offer markers
bound that ambiguity.

| Observation on the two consoles | Result |
|---|---|
| 128 last BUSY high / first later low | +62…+77 / +69…+85 Count |
| 136 last BUSY high / first later low | +62…+79 / +69…+85 Count |
| 176 last BUSY high / first later low | +69…+84 / +77…+92 Count |
| 128+8 last BUSY high / first later low | +62…+77 / +70…+85 Count |
| 136 plus 88 at slot 8 last BUSY high / first later low | +77…+92 / +90…+105 Count |
| 136 plus 88 at slot 16 last BUSY high / first later low | +77…+92 / +89…+105 Count |
| 136 plus 88 at slot 28 last BUSY high / first later low | +77…+94 / +89…+105 Count |
| 128-byte last qword, last old / first new | +50…+72 / +56…+90 Count |
| 136-byte last qword, last old / first new | +55…+90 / +63…+95 Count |
| 176-byte last qword, last old / first new | +55…+90 / +63…+96 Count |

At nominal +49/+54 the 136- and 176-byte transfers expose
`0x470080` in all 16 cursor-only visits across both console boots.
At the corresponding visits, ares reports `0x470000` and Mupen
reports the relevant terminal cursor in every sample. The 128-byte transfer
has that same endpoint, so its cursor taps leave arrival and retention
indistinguishable. The 120- and 128-byte +8 controls
remain on the same 2 KiB page. Their last-qword observation bins overlap
the corresponding aligned arms. The observations leave the size of
the device's internal transfers open.

SC64 A positive DMA_FULL taps by primary bytes / successor bytes @ slot: `136/88@8` 2, `176/88@8` 1, `136/88@16` 1.

SC64 B positive DMA_FULL taps by primary bytes / successor bytes @ slot: `136/88@8` 2, `176/88@8` 1, `136/88@16` 2.

For the 128- and 136-byte arms, the measured phase contrast
subtracts the inert-control Cause.IP2 interval from the active-transfer
interval after intersecting the CPU launch brackets. It still includes
the BUSY loop's sampling delay. The archive keeps the two marker windows
and the signed intervals for all six offsets. At the first slot both
consoles give +11…+29 Count for 128 bytes and +16…+34 for 136 bytes.
At slots three and four both lengths give +6…+24. The intervals
include the uncertainty of both marker reads.

Both reference runs passed all 1,094 functional visits under lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Mupen reports BUSY and FULL clear at every serial register visit and
new data at every independently sampled qword. Ares reaches all final
guards and exposes positive BUSY and FULL samples, but the time and
placement of intermediate states differ from the console.
Ares used the selected device code with the verified host capture horizon
increased from 1,100 to 4,400 fields. The sealed frontend hit its cutoff.
The archive retains the exact executable, difference record and sealed failure.

The cold Default and warm ALL landing batches each contain 1,318
rows with unchanged outcomes against the previously qualified main base.

## NZF1 no-Z raster publication at FREEZE and thaw

Two independent 30-second-off NTSC Expansion Pak SummerCart64 boots of
`5bf1b3d02fb5d95d841d6de6f92dffc56edb846631103a6a30b870ca4e093e88`
each completed 128 reciprocal visits. The same generated mapped list
starts at `0x227800` and ends at `0x229800` in every arm. The command
hash is `22aa172f` and the settled surface hash is `9c1ba4bd`.
NCC1's existing measured sampler is byte-identical at its
installed address `0x801a8000`. NZF1 uses its own warmed sampler
at the same scratch address.

The hardware CURRENT/STATUS visits all retain CURRENT `0x227990`
and STATUS `0x162` at both held cuts. Every frozen strip retains
the same RGBA16 values from the first snapshot to the second. At
the closed +10,816 cut, three of the four reciprocal visits across the
two boots already show the first 10 of the 12 sampled pixels on row 76.
The other visit sees all 12 still clear. The later closed +11,008 cut
shows all 12 painted on both boots. The sham arms include cases where
the late-row marker becomes visible between the two snapshots.

The signed intervals below use actual thaw and sampled-access windows
from independent visits with overlapping launch, set and thaw brackets.
The following-row marker is on row 79 for these late cases.

| H_START, programmed set age | Following-row color from thaw | Next observed CURRENT from thaw | CURRENT minus color |
|---|---:|---:|---:|
| Closed, +10,816 | +122…+251 | +410…+523 | +160…+401 |
| Closed, +11,008 | −129…+45 | +220…+329 | +175…+457 |
| Visible, +12,096 | +219…+371 | +506…+618 | +137…+399 |
| Visible, +12,288 | +26…+179 | +314…+425 | +135…+399 |

Intervals are CP0 Count. A color interval crossing zero starts at the
last unchanged pre-thaw sample and ends at the first changed post-thaw
sample. The color reads bracket watched words only. Writes of identical
values to pixels already painted remain unobservable.

The selected ares and Mupen builds each pass 128 functional visits
under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares leaves every sampled frozen pixel clear at both held cuts even
when its CURRENT matches the console. Mupen has published every
sampled frozen pixel by the first held cut. Both settle to the same
surface hash as the console.

Cold Default and the subsequent warm ALL each retain all 1,318 rows
with no outcome changes against the qualified main base.

## SBC1 span-buffer coherency

Two independent NTSC Expansion Pak direct SummerCart64 cold boots of
`c42fbed787b577925f6596acb8ae5f14ea3b1ab32b44cfb09657c71d1edbe3f8`
passed all 112 visits. The paired mode word differs by `0x00800000`
at byte 56 of the generated command list. The existing NCC1 sampler
is byte-identical at its installed address `0x801a8000`.

All disjoint visits offer `0x227800` through `0x229800`. Both lengths
and both modes have an early CURRENT of START +320 on both consoles.
The shared absolute threshold is `0x227d48` and the independently
watched RGBA16 word is at `0x581aac`. The shared cursor and color
contrasts remain in the packet.

The table uses signed CP0 Count for single-primitive minus
multiple-primitive mode. The last column subtracts the 12-draw
contrast from the 48-draw contrast within each visit order and
intersecting beam/offer window. All four early cursor readings agree
within every hardware comparison.

| H_START | Witness | 12 draws | 48 draws | Extra contrast for 36 draws |
|---|---|---:|---:|---:|
| Closed | Terminal CURRENT | −14…+207 | +466…+686 | +259…+700 |
| Closed | Raw MI.DP | +87…+297 | +471…+681 | +174…+594 |
| Visible | Terminal CURRENT | −14…+399 | +370…+686 | −27…+604 |
| Visible | Raw MI.DP | +87…+297 | +183…+488 | −114…+401 |

For closed H_START, the terminal difference corresponds to a
CPU-visible average of 7.2…19.4 Count per added draw. This interval
includes command and raster service under the measured aperture.
The programming manual's proposed idle cycles describe internal
pipeline behavior. [N64 Programming Manual, Span Buffer Coherency](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-02.html)

The separate half-alpha overlap observes `548d4c4b` at
`0x58413c` and the green-only control observes `1cd71495` at the
same word. Both pipeline modes give those words in this geometry.
The packet preserves each mode's full image hash and both witness
words independently.

Selected ares and Mupen each pass all 112 functional visits under
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
At 48 draws with closed H_START, ares has a terminal contrast of
−6,060…−5,842 Count and Mupen has +28,412…+28,611. Ares opens at
START +480 in both modes. Mupen opens at START +1,096 in
multiple-primitive mode and +456 in single-primitive mode. The
archive keeps those early cursor differences with the timing data.

Cold Default and warm ALL each cover 1,318 rows with unchanged
outcomes against the qualified main base.

## OVL1 overlapping blend dependencies

Two independent direct NTSC SummerCart64 boots passed 951 visits each
in reciprocal order. The #1682 scope ROM SHA-256 digests are
`b287b52cde164d11bb671da03382eb60681006ec8a3f172fe87e51428066cd4d`
and `f0e190417f272047e1c63f153e70b348bb34d02d8fb3fd837146edcc8895a481`.
The sampler disabled VI before the refresh gate and offered END
within brackets spanning +98 to +133 Count from the rising RI BANK
edge. Both boots recorded four distinct beam-to-END bands from
+14,988 to +23,965 Count, with VI parked for the offer. All 951
reciprocal pairs share refresh-to-END and observation apertures.
435 pairs also have intersecting beam-to-END brackets. The raw
packets retain each band and observation independently.

At X=30, Y=33, red alone yields `909590d7`, green alone yields
`14951c97` in the two overlapping geometries, and the separately
drained pair yields `4c4b4c4d`. Every no-store overlap ends at the
drained word and reproduces the same crop in both boots. Every
disjoint arm keeps `909590d7` at the watched word. Both boots
observe the red word at the 704-Count programmed age in every arm.
The first sampled chained word depends on geometry and command spacing.

| Inter-draw slot and mode | Exact overlap | Partial overlap |
|---|---:|---:|
| NoOp, multiple primitive | 1408 | 896 |
| NoOp, single primitive | 1408 | 944 |
| PipeSync, multiple primitive | 1440 | 944 |
| PipeSync, single primitive | 1472 | 944 |
| NoOp plus four NOPs, multiple primitive | 1408 | 896 |
| NoOp plus 24 NOPs, multiple primitive | 1440 | 944 |

The table gives the first programmed Count at which the independent CPU
read saw the chained word. Both orders reproduced each sampled pixel
and DP interrupt outcome. The 384-Count cursor aperture yields START
+480 in every arm, past both draw commands at the tightest cut. This
only establishes command intake. The first terminal CURRENT sample
is at age 3456. Raw MI.DP is present by the age-3584 aperture in all
arms and by age 3328 in four disjoint arms. Independent visits cannot
resolve the order of the two terminal events inside a shared interval.

For the tight partial overlap in multiple-primitive mode, a store
bracket at +605…610 Count produces `440f4411`, the same word as the
drained control tagged before red. The store at +820…825 Count
produces `041f0421`, matching the drained control tagged between
red and green. The +838…842 Count store leaves the untagged chained
result even though a matching read at +852…871 still sees red.
A store at +885…890 survives unchanged as `003f003f`. Separate
register-only visits always settle to the chained word, and the
archive retains the intervening ages where the marker was overwritten.
This bounds when a CPU store can still change the successor's blend.
The data leave open whether the successor ever sees a predecessor
value before the CPU can see it. The ROM scores functional controls,
settled color and guards, command integrity and the terminal interrupt.

The warm compact #1682 run passed all 14 visits. The SBC1 #1510:2A
scope passed 112 visits and the SRA1 #1598 compact timing row passed
on the same ROM.

## FSL1 no-Z fixed span length

Two independent 30-second-off NTSC Expansion Pak SummerCart64 direct
boots of `c8883f9ba0a7fe4c055bc0216de24e3a9b6681012e7d2fcefdc62bb413b0e982`
pass all 384 visits with H_START closed. The `EF882C3F 00552048`
primer, resident texture, first triangle, mapped START and END, and
warmed sampler are shared across the 32 placements. The sampler
installs the same 1,024 bytes at `0x801a8000` as NCH1. The seed is
START +400 on both consoles. The raw CURRENT thresholds are START
+408, +568 and +728.

Both successor spans cover exactly 4, 8, 16 or 32 RGBA16 pixels on every
one of their 128 rows. Their left edges start at x160 and x256 plus the
same shift. The table compares phase 56 with phase zero at each width.
All intervals are signed CP0 Count joined within the same visit
order, common seed and overlapping observed launch brackets.

| Width (pixels) | 8-byte units per span | 64-byte units, phase 0→56 | Crossing 1→2 | Crossing 2→3 | Terminal CURRENT | Raw MI.DP |
|---:|---:|---:|---:|---:|---:|---:|
| 4 | 1 | 1→1 | +1,313…+1,853 | +1,315…+1,758 | +2,961…+3,279 | +2,967…+3,177 |
| 8 | 2 | 1→2 | +2,274…+2,911 | +2,179…+2,715 | +4,787…+5,103 | +4,791…+5,001 |
| 16 | 4 | 1→2 | +1,888…+2,431 | +1,793…+2,238 | +3,922…+4,239 | +3,927…+4,137 |
| 32 | 8 | 1→2 | +261…+798 | +260…+793 | +753…+1,071 | +856…+1,065 |

At four pixels, phase 24 already adds +658…+879 Count to terminal
CURRENT with the same single 8- and 64-byte units. At 32 pixels,
phase 8 adds a second 64-byte unit while the terminal contrast is
−301…+15. At the same last-byte address in each row (phase 15), the
eight-pixel phase-zero case reaches terminal CURRENT 370…686 Count
earlier than the four-pixel phase-eight case. The aligned unit counts
describe changed framebuffer coverage. The internal RDRAM requests
remain unobserved. [N64 Programming Manual, Span Buffer Coherency](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-02.html)

Both reference runs pass all 384 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Their four-pixel phase 56 versus zero terminal intervals span zero.
Ares seeds at +400 and Mupen at +456. Ares uses the selected device
code with the verified 4,400-field host capture limit. Its sealed
1,100-field frontend reaches its timeout before the packet is exported.

The first scout measured the same flat extents. Its verifier assigned
upper rows of the first triangle to a successor before that successor
began. The corrected verifier uses the entire row for the first
triangle outside the successors' Y range. The qualified boots and
reference replays use the corrected ROM.

Cold Default and warm ALL each cover 1,318 rows with unchanged
outcomes against the qualified main base.

## PCR1 one CPU refill against an SP parcel

Two independent direct-boot NTSC SummerCart64 captures with an Expansion
Pak pass all 518 reciprocal visits. The scope ROM SHA-256 is
`39e685070ab109cfcace10d7a4e911105c0f6bddf67e951ced2080dd560851ac`.
The initial halfline is 192, the scanout origin is `0x560000`, and
mapped DPC START, END and CURRENT stay at `0x500000`. Normal refresh
remains enabled. The sampled RI words are retained before and after
each visit.

A single RSP-origin read transfers 320 bytes from physical `0x460000`
to DMEM `0x400`. The CPU always uses the LW at `0x801ea59c` for its
single data demand at `0x422800`. The warm and miss visits change only
the prepared tag at its index. The dry RSP worker replaces RD_LEN at
IMEM `0x5d8` with a NOP. The extra halted arm retains the SP_STATUS
store and holds HALT. Independent cursor and BUSY visits use the same
CPU LW PC. BREAK at IMEM `0x0b0c` follows a fixed local tail and the
RSP BUSY wait.

| Scanout | Realized LW opening after release | Live minus dry clean LW | Live clean minus warm SP endpoint |
|---|---:|---:|---:|
| Closed | +45…49 | 0 | +1…+20 |
| Closed | +49…53 | +16…+17 | +7…+26 |
| Closed | +61…65 | +18…+19 | +9…+28 |
| Closed | +77…81 | +11…+12 | −8…+11 |
| Closed | +93…97 | 0 | −9…+9 |
| Visible | +81…85 | +30…+31 | −8…+10 |

All times are CP0 Count. The table combines both reciprocal visits
on each boot. The CPU differences in these rows persist when both
raw RI snapshots match. The SP intervals retain the last clear and
first set Cause.IP2 samples and are confirmed by raw MI.SP and ACK.
The dry sibling SP comparisons span zero at these cuts.

In the closed sweep, the first +128, +256 and +320 public cursor
values occur in CPU read apertures of release +45…63, +61…79 and
+74…91 Count. At +77…81 Count the matched cursor is terminal, the
separate BUSY sample still reads high, and the CPU refill still costs
extra with the eight warm-worker BUSY polls unchanged. At the earlier
+45…49 opening the CPU shows zero excess while the RSP wait records
ten polls instead of eight. The samples establish a change in which
participant waits. Their independent apertures leave individual grant
order and timing within a parcel open.

Both sealed reference stacks pass all 518 functional visits under
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares's closed live-minus-dry CPU contrast stays between −1 and
+3 Count. Its first observed +128 cursor lies at the later +57…72
aperture on the forward visit. Mupen's closed contrast stays within
±1 Count, and its cursor-only visits all retain the primer cursor with
BUSY clear in the separate polls. Both complete the checked payload.

The previously qualified SDC2 and SWD1 RSP templates and the SWD1 CPU
sampler are byte-identical to the parent build. The SDC2 sealed Ares
holdout passes all 80 visits and the SWD1 sealed Mupen holdout passes all
1,094 visits on the candidate.

Cold Default and warm ALL each report 1,318 rows with unchanged
verdicts against the qualified main base. The landed ROM preserves the
loaded segments, overlays and fixed PI payload, with only the displayed
revision changing.

## PCR2 horizontal scanout phase against one SP parcel

Two independent cold direct-boot NTSC SummerCart64 captures with an
Expansion Pak pass all 380 visits each. The PCR2 scope ROM SHA-256 is
`7b477ed356ca97dff4b63f87b272988ae1c0f65e977edc8396e12657e641d964`.
The PCR1 CPU and RSP templates are byte-identical. CPU release is
`0x801ea104`, demand LW is `0x801ea59c`, and the RSP length write
is at IMEM `0x5d8`. Physical CPU target and clean alias are
`0x422800` and `0x424800`. The SP source is `0x460000`, local
destination is `0x400` and VI origin is `0x560000`. All modes
hold mapped DPC parked at `0x500000` and sample RI outside the
scored interval. The alternate launch moves the Count gate from
1152 to 1184 after the line-192 edge while preserving the release and
load PCs.

| H_START and launch | Nominal load age | Live clean LW | Dry clean LW | Live minus dry | SP BUSY polls, warm / clean |
|---|---:|---:|---:|---:|---:|
| Closed | +81 | 29…30 | 22 | +7…+8 | 8 / 8 |
| Normal, including repeated group | +81 | 30 or 53 | 22…23 | +8 or +30…+31 | 8 / 8 |
| Shifted +16 | +81 | 30…32 | 22…23 | +8…+10 | 8…10 / 8…13 |
| Normal, including repeated group | +97 | 37 | 31…44 | −7…+6 | 8 / 8 |
| Shifted +16 | +97 | 22…25 | 22…23 | 0…+3 | 10 / 8…10 |
| Normal, launch +32 Count | +61 | 49…50 | 36…38 | +12…+13 | 12 / 15 |

Times are CP0 Count. The ranges include both reciprocal orders and both
boots. The normal +81 live load takes 53 Count in seven of eight visits,
including all four visits in the repeated normal group. At that age,
all live/dry clean pairs have overlapping release and read brackets and
identical before/after RI words within each pair. At +97, same-RI dry
reads with overlapping apertures take 9…22 fewer Count with the
horizontal shift. A +32 Count launch change raises the warm worker from
eight to twelve BUSY polls throughout and exposes a dry-load stall at
+61. Its beam-relative opening of line +1251…1280 Count intersects
the normal +89 and +97 openings. At nominal +81 the clean-minus-warm
Cause.IP2 difference with normal H_START always spans zero. With
shifted H_START it is positive in three visits and negative in one.
The sampled phases show launch-dependent redistribution of the CPU
stall and SP polling. The discrete cuts leave the motion of individual
fetch bursts and their grant boundaries unresolved.

In the separate witness visits, the unmodified worker's first observed
BUSY is at nominal +45 in every physical group. The marked worker first
shows SIG0 at +41 in the normal groups and at +37 or +41 with the shifted
window. The marker is four RSP instruction slots before RD_LEN. Both
read apertures are retained independently of the CPU data visits. The
packet also keeps raw MI.SP and the Cause.IP2 bracket after BREAK.

Both reference emulators pass all 380 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Their +81 Count live-minus-dry difference in the normal and shifted
windows stays within 2 Count, and their dry +97 loads take at most
26 Count. Ares observes +45 BUSY, while Mupen reads zero through
that cut. Both preserve the settled payload, tags and IRQ/ACK guards.

The original PCR1 selector passes 518 functional visits on each sealed
reference. Cold Default and warm ALL each cover 1,318 rows with
unchanged outcomes against the qualified main base.

## SWL1 uncached CPU loads during a single SP write

Two independent cold direct-boot NTSC SummerCart64 captures with an
Expansion Pak pass all 132 visits each. The scope ROM SHA-256 is
`dc4cc822047310323417b5d41ae71de06c06544092770b9c2a9c07b4504e63a3`.
The installed SWD1 CPU sampler and RSP templates are byte-identical.
The CPU releases SP at `0x801ea0cc` and executes the patched load
or register control at `0x801ea158`. The same two prewarmed
instruction-cache lines hold the Count bracket in every visit.
The SP offers an aligned 176-byte DMA at IMEM `0x5f0`, from DMEM
`0x200` to physical `0x470000`. The CPU reads physical
`0x4700a8` or untouched `0x470200` within its 2 KiB page.

| Nominal age | Active LD tail | Active LW tail | Active LD disjoint | Active LW disjoint | Active minus inert loads |
|---|---:|---:|---:|---:|---:|
| +40 | 18…19 | 17 | 18 | 17…18 | −1…+1 |
| +48 | 18 | 17…18 | 18 | 17…18 | −1…+1 |
| +54 | 31…32 | 30…31 | 31…32 | 30…31 | +13…+14 |
| +60 | 29…30 | 29 | 30 | 28…29 | +10…+12 |
| +68 | 22 | 21…22 | 22 | 21…22 | +3…+5 |
| +88 | 18…19 | 17…18 | 18 | 18 | −1…+1 |

The elapsed values are CPU Count. The last column uses reciprocal
active/inert pairs with matching before/after RI words and intersecting
launch and opening brackets. Inert LD takes 18…19 Count, inert LW
17…18, and the register instruction 1…2 with either RSP worker.
The same-row disjoint load shows the same service penalty as the
destination. Both widths pay it.

At nominal +48, both widths return old tail data in all eight active
visits. They open at release +50…54 and close at +68…72, straddling
the independent post-WR_LEN marker at +58…67 with matching launch
brackets and RI words. Nominal +54 still returns old while closing at
+85…90. At nominal +60 both widths return new in all eight active
visits. The separate early completion marker is +83…92 with the
write and +58…67 in the dry control. The marker brackets are
from distinct visits and leave the ordering of individual bus grants
and exact tail publication unresolved.

Both sealed reference stacks pass all 132 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares takes 1…2 Count for LD and 17…21 for LW. Its +54 LW still
reads in 17…18 Count, and its +60 tail reads remain old. Mupen takes
1…2 Count for both widths and returns the new tail data at +48.
The original SWD1 selector passes all 1,094 visits on sealed Mupen.

Cold Default and warm ALL each pass 1,318 rows with unchanged
outcomes against the qualified main base.

## PCR3 SP parcel length across VI launch phase

Two independent cold direct-boot NTSC SummerCart64 captures with an
Expansion Pak pass all 220 visits each. The scope ROM SHA-256 is
`cf6976b2fb6751e3835552aad69d4c40dca5b6815136c8c9c6eb593d36fa6dfe`.
The CPU release and timed LW remain at `0x801ea104` and `0x801ea59c`.
The CPU and RSP templates are byte-identical to PCR2. The launch gate
immediate in the CPU scratch image and the read length immediate at
IMEM `0x518` select the treatments. The RSP offer remains at
`0x5d8`. The source is physically `0x460000`, DMEM is `0x400`,
and the CPU demands the same word at `0x422800`. The scope verifies
each short DMA's written prefix and untouched suffix.

| Resident CPU, SP read bytes | Closed BUSY polls | First normal gate with extra polls | First normal gate with extra polls in every visit |
|---:|---:|---:|---:|
| 128 | 5 | +40 | +40, 9 polls |
| 256 | 7 | +28 | +28, 11 polls |
| 320 | 8 | +16 | +24, 12 polls |

Each first increase and its rounded 12-Count nominal spacing
reproduces on both cold boots. The 320-byte warm read still has
8/12-poll splits at +16 and +20. The 256-byte warm read returns
to 7 on one +32 visit and two +36 visits. The cold packets keep both
orders and the actual beam and IRQ brackets.

Closed CPU live-minus-dry clean misses add +7…+8 Count at all five
anchors. The largest visible excess is +31 Count, reached at +8 on
cold A and +4 on cold B. The warm 320-byte worker still polls eight
times there. At +16, reciprocal comparisons with identical RI
snapshots and overlapping fitted LW openings include −1 Count on
cold A and 0 and +22 on cold B, all with fifteen polls in the live
clean-miss worker. At +40 every visible visit adds five to seven
Count in the same-RI comparisons, while the 128-byte warm worker
adds four polls. The data show where the two effects coincide and
where their onset separates. The cuts and brackets leave the exact
reservation boundary and time within an individual parcel open.

Five independently recorded VI transitions precede the original
line-192 bracket. Successive same-geometry line-192 observations
average 783527.38 and 783527.33 Count on the two cold boots. The
six-edge constant-local-period fit leaves a 20…32 Count aperture
for line 192. A separate fit imposing a constant field period
over each uninterrupted same-geometry stretch gives about 12…20
Count. The raw brackets and the phase pairs remain available
independently of either fit.

Both sealed emulators pass all 220 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares reports 2/4/9 warm polls at all visible offsets and 0…+2
Count of visible live-minus-dry CPU excess. Mupen reports no positive
polls and stays within ±1 Count. Both preserve the settled payload and
raw IRQ/ACK guards.

The original PCR2 selector passes 380 functional visits on each sealed
reference. Cold Default and warm ALL each pass 1,318 rows with unchanged
outcomes against the qualified main base.

## SWQ1 queued SP write and CPU read admission

Two independent direct cold NTSC SummerCart64 boots with an Expansion
Pak pass all 320 visits each. Scope ROM SHA-256
`3712a4858019a105ed15dd82384a3d2a2a1e54d2024740c38e48637b04d5d56a`.
The SWD1 CPU and RSP templates, queue patch and marker template are
byte-identical. The warmed CPU release SW and LD remain at
`0x801ea0cc` and `0x801ea158`. The first WR_LEN is at IMEM
`0x5f0`. With gaps of eight or sixteen instruction slots, the
second WR_LEN is at `0x610` or `0x630`. The inert second offer
uses the same primary write and programming instructions.

The CPU data taps are the successor head `0x470200`, tail
`0x470250`, and untouched qword `0x470280` in the same 2 KiB
row. The table groups the nominal +72 visits by their measured
release-relative opening. Times are CP0 Count.

| Opening bracket | Active successor head or tail | Active untouched qword | Inert data loads |
|---|---|---|---|
| +73…76 | 25 old at 19 Count | 12 sentinel at 19 Count | 19 Count |
| +75…78 | 23 new at 29…30 Count | 12 sentinel at 29…30 Count | 18…19 Count |

Both offer gaps and both reciprocal orders contribute to these two
groups. All active head and tail reads are old at nominal +70 and
new at +74. With either gap, the same-RI matched active-minus-inert
penalty at +74 is +10…+11 Count on the untouched qword. It drops
to +8…+9 at +76. These results support shared bus admission delay:
the untouched word incurs the same stall while its payload remains
constant. The observed openings overlap and leave the exact
successor grant edge unresolved.

Independent physical marker envelopes are +53…67 for the first
offer and +58…77 or +63…87 for the active second offers. The
separate +68/+72/+76 register visits show BUSY high and FULL clear
when the second offer is active, and BUSY/FULL both clear with the
offer inert. The independent cursor visits show `0x470258` and
`0x470088` respectively. The cursor read itself takes 12…14
Count. Its aperture and the earlier old-data reads remain separate.

Both sealed emulators pass all 320 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
They return in 1…2 Count for both offer gaps. At nominal +72
selected Ares always returns old destination data and selected Mupen
always returns new. Ares observes BUSY high at two of twelve active
register visits, Mupen at zero of twelve, and each console at twelve
of twelve. The original SWL1 selector passes all 132 visits
on each sealed stack.

Cold Default and warm ALL pass 1,318 rows each with unchanged
verdicts against qualified main.

## SLO1 buffered store and later SP read

Two direct cold N64 boots pass all 500 visits each with the scored
SLO1 ROM. The one-store and four-store arms both return the old tag
with a 44-slot delay and the new tag at 188 slots. At 116 slots the
one-store arm returns new and the four-store arm returns old on
both RI BANK phases and both boots. The diagnostic sweep puts the
first sampled new tag at slot 100 with one store and 136 with four.
[Fixture and decoder](../rdp.md#slo1-sp-read-after-a-buffered-cpu-store)

At slot 116 the four-store issue aperture is +89…+93 Count from
release. The separate leading and trailing SP markers are
+101…+108 and +109…+116 Count. The leading marker precedes RD_LEN
by eight resident RSP slots. Across the separate visits, its
earliest bracket endpoint is at least eight Count after the
latest CPU issue endpoint. The old DMEM tag, followed by the new
tag in backing RDRAM, shows that the later SP offer can read ahead
of the buffered write. These brackets locate the CPU and SP
observations around that window and leave the precise RI grant
time open.

Independent four-store SYNC brackets are +91…+94 Count at slot
116. The following same-row read closes at +144…+145, compared
with +116 after one store. The four-store tagged and untouched
same-row SP reads both retire at +129…+136, versus +117…+124 for
the SP sham. The bundled controls score the late ordered read,
the post-issue offer and the retirement delay separately.

The compact Default case passes all 150 cold visits and takes
94.638 ms on the normal warm USB path. The 500-visit USB sweep
passes in 192.301 ms. The compact case covers every scored anchor
and keeps the extra launch positions available through the sweep.
The inherited SWQ1 holdout passes all 320 visits.

The source-matched ares reference passes the SLO1 verdict. It
first returns the new one-store tag at slot 108 and returns the
four-store new tag at 136. The hash-matched Mupen reference with
both trials enabled reproduces the tag split at slot 116. Its
tagged, untouched and inert retirement brackets overlap there.
The ROM reports −7 Count against a minimum resolved lead of +1
from the sham to active retirement. With both trials disabled,
the same Mupen executable returns the new tag after four stores
at slot 116 and fails the payload ordering check.

The exact scoped ROM and packets are archived under
`runs/85b2d372ff64d7208b75106937c6f4068958b7872f7bfc4752dfa0b01a10a2e7`.
The addressed request SHA-256 is
`7efd13cb49b44e4a4c47a768d61480122bd9ea98fdd6ab3deda92d8e798ae447`.

## PTP2 mixed SP and CPU refill pressure

The [PTP2 scope](../rdp.md#ptp2-mixed-sp-and-cpu-pressure-on-populated-0e-tiles)
completed 96 visits on each of two direct-boot NTSC SC64 captures with
an Expansion Pak. The exact cold scope SHA-256 is
`31abcb9e85d347d9bc24f5e43fa41c684e9760c5beeb1798ef04701c9973504a`.
The raw packets are
`bf4078e6e1fd4bde120800cf1c9faa0a1faa95a9dcc59177bafa62fac97505b4`
and `f8adae8bea6847a361f2b2f8f98b4df293ab9b6bb1b1c452526a23e2f33c7183`.
The addressed request SHA-256 is
`c4c7a8300e1c075802a75f9e237f89ea885a741923f9b91a4eefed2774f8273e`.

All four physical reciprocal pairs agree at the two shared cuts. Byte
advances are relative to the common mapped START. The four-way
cohorts have intersecting Count and beam apertures. Both RI snapshots
are retained and the opening RI word varies within those cohorts.

| Treatment | CURRENT at +48,000 Count | CURRENT at +60,000 Count |
| --- | ---: | ---: |
| Warm CPU, parked SP | 4,176 | 5,136 |
| Clean CPU, parked SP | 4,048 | 4,976 |
| Warm CPU, mixed SP | 4,048 | 4,976 |
| Clean CPU, mixed SP | 3,968 | 4,736 |
| Clean-by-mixed signed interaction | +48 | −80 |

The register-only parked and local-only RSP arms match the warm CPU,
parked SP cursor at both cuts. The active worker adds 92 reads and 72
writes across four rounds. Its independently observed fourth round
completes at +78,114…78,386 Count, versus +72,739…72,884 for the
local-only worker. Both arms continue through the +60,000 cut.
The retained counter deltas span 33,466…33,600 DPC_TMEM ticks for
parked SP and 33,928…34,240 for mixed SP on the first boot.

Physical terminal CURRENT spans +114,308…114,452 Count with the CPU
idle and SP parked, and +116,994…117,392 with mixed SP. The raw MI.DP
visits bracket +118,275…118,412 and +120,451…120,716 respectively.
The signed clean-by-mixed raw MI.DP intervals are positive in all four
cohorts (+237…+913 Count across their bounds). The corresponding
terminal CURRENT intervals span zero. The 128-Count endpoint polling
cadence limits the timing resolution.
Clean CPU loads with SP parked take 29 Count at the first bracket
and 19…22 at the last, versus 2 at both with warm data.

Both sealed native stacks pass the 96 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Both give zero clean-minus-warm cursor contrast at both cuts. Ares
reproduces −160 bytes for mixed-minus-parked at +60,000, with zero at
+48,000. Mupen gives zero at both. The archive retains raw registers,
individual Count brackets, and the signed phase-matched comparisons.

Cold Default and warm ALL pass 1,318 rows each with unchanged
verdicts against qualified main.

## SIC1 SP service under CPU refills

The [SIC1 scope](../rdp.md#sic1-sp-service-under-cpu-refills) passed
50 visits on each of two independent direct NTSC SC64 cold boots with
Expansion Pak. The exact scoped ROM is
`28ed62956a77de6d8bbd553112ad63b2c7bd56fa1f9581496f92c4cd817bc63a`.
The raw packets are
`6f63cf0199eaf8656a617823ca2a757058a02c17dc987697c529c60307f353fb`
and `b28cebb191014973eaa7c84981c4b55ce20810e5247c61eac69ebbdccf0c392c`.
The addressed request SHA-256 is
`50539125cde826a36d309624c8f352784bb91ce36f8cea82a32ee986109ea18a`.
The compiled 268-byte RSP image matches the qualified SCA1 worker
byte for byte. All live visits retire 320 descriptors and check the
local payloads, every destination slice and the DMA guard words.

| Signed completion difference | H_START closed, Count | H_START open, Count |
| --- | ---: | ---: |
| I-conflict minus I-warm with DMA | +2,496…+2,943 | +5,662…+6,362 |
| I-conflict minus I-warm with dry worker | −117…+154 | −51…+204 |
| Clean D replacement minus warm D with DMA | +5,166…+5,453 | +7,539…+8,028 |
| Dirty minus clean D replacement with DMA | −128…+460 | −626…+360 |

The table encloses signed reciprocal comparisons with intersecting
launch and empty-END apertures. Comparing only equal opening RI words
still gives +2,535…+2,943 Count closed and +6,004…+6,362 open for the
live instruction contrast. Closed dry instruction visits enter 2,160
warm targets and 216 conflicting targets through the observed
completion, despite overlapping dry completion intervals. In the
closed live-DMA visits the apertures and target counts are reported
separately. The first four instruction tags, their replacement by the
second four, the final tags and the eight-target execution count all
agree with the prepared index mapping.

The independent closed-beam cursor visits show the warm instruction
arm in DMA group 23 or 24 at +6,013…+6,026 Count, and the conflicting
arm in group 20 at the later +6,182…+6,204 aperture. Groups are
zero-based, and the direction and byte offset are decoded from the raw
RDRAM address. The late cut is taken at a CPU block boundary, so its
aperture alone does not identify which DMA direction incurred the delay.

Both selected native stacks pass 50 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Their live I-conflict completion contrasts overlap zero in each VI
state. Ares also overlaps zero in clean-minus-warm D. Mupen adds
+5,395…+5,639 Count for clean versus warm D even on the closed dry
worker, whose physical intervals overlap. The archive keeps the
complete signed pairs and observations with and without the SP cursor
tap.

The initial landing candidate skipped #551 in warm ALL after an
unsupported port-2 INFO classification (`0x402`). The neighboring
single-port P2 rapid READ and all-port burst preflight recognized the
controller, and both same-lease main batches passed #551. The rapid
READ cases now share the existing bounded unsupported-type
confirmation before entering the 256-read train. The initial failure
and same-lease baseline are retained with the final qualification.

The corrected cold Default and warm ALL each pass 1,318 rows
with unchanged verdicts against qualified main. #551 matches in both.

## RWS1 closed-beam SP row widths

The [RWS1 scope](../rdp.md#rws1-closed-beam-sp-row-widths) completed
all 140 visits on each of two independent direct NTSC SC64 cold
boots. The exact cold scope ROM is
`09c77bb105fe34d448abeb1586b97bb45f794e2567f693ea5bd91fb085450484`.
The raw packets are
`28d525065d63ec565b4f94603f88f56eef5727a9cf2f3534953744f52ae38e51`
and `55a18cc6b4a8de9d3647c8d4105d9bb2fe01274f45bd8aa23db03b630812fb05`.
The addressed handoff SHA-256 is
`0a40b78cef280626cbecf4bfbc4a681c68ad27c20b1006ffa17bcb2d774d7b28`.
The SDC2 and PCR3 sampler and worker images are byte-identical to
the qualified parent.

With a warm CPU and phase-zero BUSY polling, 64-row completion
brackets measured from HALT release are as follows. All spans include
the reciprocal visits.

| Incoming width or control | SC64 Count | Ares Count | Mupen Count |
| --- | ---: | ---: | ---: |
| Local-only | 1,406…1,425 | 1,406…1,425 | 1,290…1,309 |
| 32 bytes | 2,566…2,585 | 1,508…1,526 | 1,392…1,410 |
| 200 bytes | 3,640…3,672 | 2,653…2,672 | 1,392…1,410 |
| 320 bytes | 4,524…4,542 | 4,379…4,397 | 1,392…1,410 |

The first clear sample is usually poll four or five for 32 bytes,
poll eight for 200 bytes, and poll eleven for 320 bytes. The
single-row visits consistently use five, eight, and eleven polls,
respectively. Ares reports one, five, and eleven in phase zero.
Mupen reports one at all widths and phases. Both selected stacks
complete all 140 functional visits under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

Clean CPU replacements extend physical 64-row completion by
+416…+634 Count for 32 bytes, +1,239…+1,462 for 200, and
+2,704…+2,912 for 320 at the original poll phase. The 200-byte
cohorts share the observed END and release brackets and opening
RI word. The archive retains those fields for all comparisons.

Adding one scalar slot before the first BUSY check while removing
one after the loop shifts the physical 200-byte train by
−192…−142 Count at matched apertures and opening RI. Its most
frequent poll counts move from eight to seven or eight. The
corresponding dry intervals overlap. Cumulative Count includes
the repeated offer cadence and any stalls. The encoded first-clear
slot and the individual poll counts remain available separately
from that elapsed interval.

Cold Default and warm ALL each pass all 1,318 rows with unchanged
verdicts against qualified main.

## SWF1 outgoing SP queue release

[SWF1](../rdp.md#swf1-sp-local-full-and-busy-on-outgoing-writes) ran on two independent
cold NTSC Expansion Pak SummerCart64 direct boots. Both completed all
920 visits with valid payload, beam, device, and interrupt guards.
The reciprocal visits agreed on all resolved falling slots.

| First bytes | Successor gap | Queued FULL fall | First-only BUSY fall | Queued BUSY fall |
| ---: | ---: | ---: | ---: | ---: |
| 128 | 8 | Low at first sample (+9) | +22 | +31 |
| 136 | 8 | +13 | +26 | +42 |
| 152 | 8 | +13 | +26 | +42 |
| 176 | 8 | +13 | +30 | +42 |
| 128 | 16 | Low at first sample (+17) | +14…+17 | +34 |
| 136 | 16 | Low at first sample (+17) | +22 | +38 |
| 152 | 16 | Low at first sample (+17) | +22 | +38 |
| 176 | 16 | Low at first sample (+17) | +26 | +38 |

Slots are instruction positions relative to the first WR_LEN. The
resolved FULL falls precede first-only BUSY by 13–17 slots and
queued BUSY by 29 slots. A low first sample leaves earlier FULL
behavior unresolved. CPU release-to-IP2 comparisons against the
register-only shams include zero in the pooled signed window
(−14…+14 Count). The packets retain actual CPU timing and VI/RI
samples alongside the local register values. Local MFC0 response
latency remains unresolved within each instruction slot.

Scoped ROM SHA-256
`6e92fa9503de5aa65c2f4a055941109395ef31203b67ce76c65cc91fb2d8ca9e`.
Cold packet SHA-256 values are
`d0143b7fb9a64e331992ffc84c6a5628c3ac7bbc2b97ea02d2a8ec62109efa96`
and `232f966fc70c069f4ce4a4b91b8ebd191b67327cb68b0d81c512356f266b44a8`.

Both native replays complete 920 functional visits under reference
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Selected Mupen samples zero in every local FULL and BUSY tap.
With the sealed Ares device objects, the early queued FULL fall
is at +15 for 136 bytes, bracketed by +17…+23 for 152, and by
+24…+32 for 176. Ares also sees FULL high on the 128-byte early
arm. The Ares capture uses a relinked packet launcher with a larger
host frame budget. The RWS1 control reproduces its selected packet
byte for byte with the same launcher.

Cold Default and warm ALL each pass all 1,318 rows with unchanged
verdicts against qualified main.

## RWP1 closed SP row page order

[RWP1](../rdp.md#rwp1-closed-sp-row-page-order) completed all 192
visits on each of two independent cold NTSC Expansion Pak
SummerCart64 direct boots. The same cached CPU sampler and resident
RWS1 worker kept the offer, poll, and BREAK PCs fixed. Checks
covered the source backing, local contents and sentinels, terminal
cursor, fresh MI.SP and ACK, and the parked DP and closed VI.

The modal counts below use descriptors 2–64 across both visits and
both boots. Each cell gives same-page / different-page predecessor.

| Bytes | Initial poll slot +3 | +4 | +5 |
| ---: | ---: | ---: | ---: |
| 32 | 4 / 5 | 4 / 5 | 4 / 4 |
| 128 | 6 / 7 | 6 / 7 | 6 / 6 |
| 200 | 8 / 8 | 7 / 8 | 7 / 8 |
| 216 | 8 / 9 | 8 / 9 | 8 / 8 |

At the +3 poll offset, the 1024-byte forward and reverse orders
move the modal extra poll with the page change at identical
physical addresses. The 2048-byte train preserves the +64 offset
and changes page on every request. The same-page alternating
control preserves both offsets and gives the shorter modal
count throughout the train. The 512-byte train shows the longer
count every fourth request for the three widths that resolve
the split at +3. The 200-byte split is visible at +4 and +5.
Outlying samples remain in the raw packets. The measured poll
steps constrain the service edge at the three guest offsets.

Among +3 cohorts with overlapping launch and matching initial
RI, 2048 stride minus forward 1024 stride is +156…+192 Count
at 32 bytes, +127…+192 at 128, −18…+33 at 200, and +127…+178
at 216. These signed totals include all 64 descriptors and end
at the fresh BREAK interrupt.

Both exact native reference stacks complete all 192 visits under
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares reports +3-phase poll counts of 1, 3, 5 and 5 for increasing
width. Mupen reports one poll at each width. Both report identical
poll counts across address orders at each width and phase.

Scoped ROM SHA-256
`a9302b0335e86f5024ae1eee1f44eb63d967bc836bf593aaa68fb6061c2b74e2`.
Cold raw packet SHA-256 values
`78e988f76550f7c77f3df6b28fe74951a3084f415a1da3d485bf86425620083a`
and `9a4b98b7fcbe63b40af1b3ab25c565cbe95193605d0e69a5478438e0d5954c83`.

The maintained RWS1 profile also completes all 140 visits on a
separate cold boot. Its warm read rows reproduce all modal even
and odd poll counts. They match 4,195 and 4,194 of 4,224 individual
poll counts against the two original boots, which match one
another on 4,192. The full packets retain the sporadic long polls.

Cold Default and warm ALL each pass all 1,318 rows with unchanged
verdicts against qualified main.

## SWT1 third outgoing SP write

[SWT1](../rdp.md#swt1-third-outgoing-sp-write-admission) completed
all 268 visits on each of two cold NTSC Expansion Pak SummerCart64
direct boots. The first two payloads, independent guards, and
settled MI.SP and ACK checks all passed. The resident writer
template and CPU sampler match SWF1 byte for byte. The third
address setup uses scalar slots previously occupied by NOPs.

| First write | Third address stage | Third WR_LEN | Data written at `0x470400` |
| ---: | --- | --- | --- |
| 128 | +9/+10 | +11…+16, +56 | 32 bytes from DMEM `0x600` |
| 136 | +9/+10 | +11…+16, +56 | 32 bytes from DMEM `0x400` |
| 128 or 136 | +54/+55 | +56 | 32 bytes from DMEM `0x600` |
| 128 or 136, second length inert | +9/+10 | +13 | 32 bytes from DMEM `0x600` |

All third writes reach settled DRAM_ADDR `0x470420`. The third
destination stays untouched in the paired inert-length visits.
In 136-byte arms the third length produces a write even before
SWF1's +13 FULL edge. The copied words identify a second-source
substitution despite acceptance of the third destination and
length. The +56 early-stage arm retains the substitution after
both earlier transfers drain. The observations leave open when
the source address was overwritten or which write was lost.

In the 136-byte staged-pair control, FULL is low at the first
sample at +12 and remains low through +17. With a third length
at +11…+16, each immediate next-slot FULL sample is high.
The corresponding 128-byte early active taps read low.
The independent CPU cursor reads for third slots +12 and +14
see `0x470200` in the 136-byte arm and `0x470400` in the
128-byte arm at +67…+82 Count from release. Later reads at
+84…+100 Count see `0x470420` in both. The staged no-third
control ends at `0x470258`. All 352 tap-to-quiet comparisons
across the boots agree on the whole backing payload.

First-only local BUSY samples at slots +17/+21/+24/+27 are
`1100` for 128 bytes and `1110` for 136 with no second setup
or inert +6/+7 staging. Inert +14/+15 staging changes these to
`0000` and `1100`. The late MEM-only control gives `1000`
for 128 and `1110` for 136. Late DRAM-only reproduces the
no-setup samples. This ties the earlier BUSY observation to
the address programming on the tested schedule, with the second
length always inert.

Both sealed reference stacks complete all 268 visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares leaves the third destination untouched for the 128-byte
+11 offer and 136-byte +11/+12 offers. Afterwards it uses the
intended third tag. Mupen uses the intended third tag for all
six offers at either width and reports zero at all local
FULL and BUSY taps.

Scoped ROM SHA-256
`f731224b7d8aebc8efcf257311a8ace21bb47d6f539f6a805a650c709086e7ee`.
Cold raw packet SHA-256 values
`613115f728f7074738cca9621b076b6d5f8e86adf3201104fcd63b4910f04c22`
and `62ec10c6772190a8c3f487ea5c58cdb1bf49354971ac645c5c523bf929ab744d`.

Cold Default and warm ALL each pass all 1,318 rows with unchanged
verdicts against qualified main.

## SIM1 one CPU instruction miss against an SP parcel

[SIM1](../rdp.md#sim1-one-cpu-instruction-miss-against-an-sp-parcel)
completed all 352 visits on each of two independent cold NTSC
Expansion Pak SummerCart64 direct boots. The CPU opens at the
same cached JALR and records the first MFC0 at the fixed target
`0x80440000`. An aligned fill of `0x80444000` replaces the
target tag for the I-miss arm. The target's adjacent line stays
warm. The data comparator keeps the target resident and changes
the D-cache seed for the same dependent LW. All tags, device
brackets, payloads, and ACK guards pass. The PCR1 CPU sampler
and SP worker template remain byte-identical to the original.

Warm branch-to-entry is 3 CPU clocks in all hardware visits
with normal data operands. With dry SP and the conflicting
instruction tag it is 53–54 clocks, including the branch.
The following interactions subtract the dry miss-minus-warm
contrast from the live miss-minus-warm contrast. Reciprocal
arms within each boot share actual launch and opening brackets
and identical RI values at both ends.

| SP transfer | CPU opening after HALT release, Count | Extra I-entry CPU clocks | Extra SP BUSY polls |
| --- | ---: | ---: | ---: |
| Read 320 | +47…+50 | −1…0 | +2 |
| Read 320 | +51…+54 | +27…+29 | +3 |
| Read 320 | +63…+67 | +32…+33 | +3 |
| Write 176 | +47…+50 | 0 | +3 |
| Write 176 | +59…+63 | +26 | 0 |

At the earlier read phase, the matched data-miss control adds
30–31 CPU clocks after target entry and three SP BUSY polls.
This distinguishes that load response from the branch-target
refill at the same programmed opening. The matched write
comparison at the late +107…+110 opening still adds 2–4 CPU
clocks to I entry with zero extra SP polls. The captures leave
the cause of that late remainder unresolved.

Independent read cursor visits show +128, +256 and +320 bytes
in operand brackets +50…+68, +58…+77 and +86…+104 Count from
release. BUSY is still high at the terminal cursor cut. The
write shows +128 at +50…+67 and +176 at +58…+78, with BUSY
still high at the latter cut. The CPU branch-opening stamps
in the table precede these independent operand brackets.
The raw SP BREAK and MI observations remain distinct from
cursor and BUSY publication.

Both sealed reference stacks complete all 352 functional visits
under lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Dry conflict branch-to-entry is 46 CPU clocks on Ares and 51 on
Mupen. Both have zero I-entry clock interaction and zero extra
SP polls across the read and write sweeps.

Scoped ROM SHA-256
`83795473c2266f5797e19df3faf0a489a5128edf2d8b21bccec9ba58c79ff0f9`.
Cold raw packet SHA-256 values
`42a8c8942688ecbd96b615b051c0b05dc96d49804db4d217863fcd04d22578e5`
and `4b18b97b378604bc47745a2379ead454c9175958fe0749921bef6e51f6f3502b`.

The SIM1 link exposed an existing #398 checkpoint-table alias.
The [register deadline repair](rsp-execution.md#checkpoint-alias-exposed-by-the-sim1-link)
restores +2,176 bytes at all six comparisons in cold Default
and warm ALL, each with 1,318 passing rows and no verdict
changes against qualified main.

## RWE1 SP row widths at the VI line edge

[RWE1](../rdp.md#rwe1-sp-row-widths-at-the-vi-line-edge) passes
all 192 visits on each of two independent direct-SC64 cold boots.
The linked RWS1/RWP1 CPU sampler and resident worker templates
are byte-identical. The paired first-offer BREAK proxies fall
within +14…+33 Count of HALT release. The three consecutive beam
edges before launch give a typical line period of about 2,975 Count.

| Descriptor | Peak polls, V_START closed | Peak polls, V_START passing | Peak ordinal at ages +768 / +1152 / +1536 |
| --- | ---: | ---: | --- |
| 32-byte read | 7–13 | 11–16 | 59–60 / 49 / 38–39 |
| 200-byte read | 9–10 | 14–21 | 39–40 / 32–33 / 25–26 |
| 272-byte write | 17–18 | 20–22 | 39 / 32 / 25 |

All 24 vertical comparisons with overlapping measured release
windows and equal opening RI words give +2…+12 polls for
passing minus closed V_START. The longest runs move earlier
in the train as the launch moves later. Their reconstructed
openings for 10 or more polls lie about −14…+58 Count from
estimated line 194. The independent prefix replays retain their
own IRQ brackets and match the corresponding leading poll list
in 121 of 144 replays. Automatic refresh remains enabled, and
the remaining closed-window peak does not identify which part
of a transfer waited or whether service was interrupted.

After subtracting 4.5 Count per poll, the 200-minus-32-byte
contrast has bracket midpoints +40.5…+51.5 Count. In the
independent scalar train with no BUSY polling, the 200-minus-128-byte
completion brackets are within −18…+18 Count with zero midpoint
difference in all eight pairs. Both live arms cost +83…+120 Count
relative to the inert length slot. This bounds the width effect
in the scalar program and leaves the excess in the polled program
to be explained.

Both SM64 references under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
complete all 192 visits. Ares peaks at 1, 5 and 6 polls by width,
with a −6.5 Count polled residual midpoint. Mupen peaks at one
poll for every width, with a zero residual midpoint.

Scoped ROM SHA-256
`89f630811a6226988862d859f6e65c85aca803adbe74369ae43a3ba93592098c`.
Cold raw packet SHA-256 values
`a016a721cd1743b2c6f39fb41dbc93c4328607f9994bc3131fd52ded1cf70bc4`
and `4534265fa973ed89dc6d7987eda3f7ec9fc28eba94382007d9299c96da28f790`.

The exact unscoped candidate repeated cold Default and same-boot
warm ALL with all 1,318 rows per batch and unchanged verdicts.
The initial warm ALL run rejected all 20 #1431 visits. The same-lease
main ROM passed, and the linked #1431 measurement instructions
and scratch image match. A diagnostic export after measurement
retained both raw #1431 packets and passed every guard. The
failure remains unresolved. The archive retains the failed,
diagnostic, and passing exact-ROM captures with the original
#1431 guards and timing limits.

## SLT1 local BUSY and DMEM observer timing

[SLT1](../rdp.md#slt1-local-busy-and-dmem-observer-timing)
passes 240 visits on each of two direct-SC64 NTSC Expansion
Pak cold boots. Each packet gives 120 signed comparisons
with equal opening RI words and overlapping CPU release
brackets. The RWE1 CPU sampler and resident worker images
are byte-identical. The scalar tap offer stays at IMEM
`0x530`, with tap PCs `0x544`, `0x584` and `0x834`.

At gap 20 both BUSY and the disjoint DMEM LW add +25…+62
Count relative to live NOP over 64 descriptors. Every
midpoint is +43.5 across the three lengths and both RI
strata. Subtracting the inert contrast gives +7…+80 Count,
also centered at +43.5. The direct BUSY-minus-LW interval
is −18…+18 Count with midpoint zero. All gap-4, gap-192
and inert contrasts have midpoint zero. This locates a
cost shared by the two observers at the tested gap. Their
internal service order remains unobserved.

Replacing the two post-poll DMEM loads with scalar zero
assignments saves 29…72.5 Count by midpoint. Raw BUSY
poll totals change by −5…+5. Using the inherited
4.5 Count per poll calculation, the 200-minus-32-byte
residual is +23…+70.5 Count with midpoints +40.5…+52.5
with the loads, and +19…+68.5 with midpoints +37…+50.5
with the scalar work. The width effect persists after
changing those two instructions.

Both locked native stacks pass all 240 functional visits
and give zero midpoint at gap 20. Their 200-minus-32-byte
polled residual midpoints with loads and with scalar work
are −6.5 and +8 Count for Ares, and zero in both Mupen
arms. These are descriptive timing results.

The maintained RWE1 scope completes 192/192 visits on
the same linked build, with the same payload hashes as
both archived boots. The archive retains the individual
polls and the same-RI launch comparisons.

Scoped ROM SHA-256
`d30272cfccc104c4db17df55f90620f133d9eb1c21801f3cd005a4428a88145a`.
Cold raw SHA-256 values
`9d81b19bc79f0cbfb4fbfc2ddf900459083d1c0cb5b5be87e901b6f4ac041dcc`
and `29d6e991fb274317336516727fa736bf99f07c2ce581e5638a2126e73e6150cb`.

The exact unscoped candidate completes all 1,318 rows in both
cold Default and same-boot warm ALL with unchanged verdicts.

## SWA1 third SP address-write order

[SWA1](../rdp.md#swa1-third-sp-address-write-order) passes all
192 visits on each of two independent direct-SC64 NTSC Expansion Pak
cold boots. All backing words agree across the two packets.
The installed CPU sampler, resident writer and successor template
are byte-identical to SWT1. Experimental address writes and the
early interrupt marker occupy the original NOP slots.

With a 128-byte first transfer, every +56 third length copies the
intended third source to `0x470400`. With a 136- or 176-byte first
transfer and an active +8 successor, the result depends on the
address slots.

| Third-address schedule | Settled result of third WR_LEN at +56 |
| --- | --- |
| MEM +9…+12; DRAM +55 | Second local source at `0x470400` |
| MEM +13…+15 or +54; DRAM +55 | Third local source at `0x470400` |
| DRAM +9; MEM +10…+15 or +54 | Third local source at `0x470200`; `0x470400` untouched |
| MEM +9; DRAM +10 | Second local source at `0x470400` |
| MEM +9; DRAM +10; MEM rewrite +54 | Third local source at `0x470400` |
| MEM +9; DRAM +10; DRAM rewrite +55 | Second local source at `0x470400` |

The DRAM-first arms replace the first 32 bytes of the successor's
88-byte output, retain its remaining bytes, and settle DRAM_ADDR
at `0x470220`. All measured inert-successor arms deliver the third
source to `0x470400` and leave the second window untouched.

The independent +20 marker spans +73…+82 Count in the no-address
shams. Staging an address at +9 with an active successor moves the
entire observed bracket by five Count at every width. The signed
interval is −4…+14 Count across the two independent observations.
The inert-successor +9 controls and the MEM-only +12/+15 active
controls have identical brackets to their shams. The issue delay
within those bounds and when the address takes effect remain open.
The marker shift occurs at 128 bytes with the correct third payload,
and the +12 MEM write still gives the second-source substitution at
136 and 176 bytes with the sham marker bracket.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
Ares and Mupen pass all 192 functional visits, use the intended
third source and destination in all 126 +56 offers, and report
identical +20 marker brackets within each matched-width cohort.
Each misses the same 52 hardware payload decisions.

Scoped ROM SHA-256
`e0cb9161ca1dc1b753b25c08ed8bd89699bd368d64db8085a823fc19600266b6`.
Cold raw packet SHA-256 values
`0e2f7a97270a8097ccee8988e6afdc941a0a4b671a8c0e534634c3e8f64e967a`
and `8e8571d70342c2ad0e9f8cb650a196f4afd2f88660a58dcb22191109df7c92c5`.

The maintained SWT1 profile passes 268 visits on the same link.
All 268 destination windows and local samples match both
original SWT1 cold captures. Cold Default and same-boot warm ALL
each complete 1,318 rows with unchanged verdicts against main.

## SIE1 instruction refill at SP parcel edges

[SIE1](../rdp.md#sie1-instruction-refill-at-sp-parcel-edges)
passes all 716 visits on each of two direct-SC64 NTSC Expansion
Pak cold boots. The ordinary sampler, target and SP worker are
byte-identical to SIM1. The installed release, branch and return
remain `0x801ea154`, `0x801ea510` and `0x801ea518`. In the
predecessor arms the substituted sled instructions start at
`0x801ea4e0`.

The adjacent-slot increases below cover both boots and reciprocal
visits. Slot ranges denote the location of the upper sample in
each observed step. CPU clocks come from the paired Count reads.

| Transfer | Upper sled slot | Additional entry clocks | Change in SP BUSY polls |
| --- | --- | --- | --- |
| 320-byte read | 89–90 | +34…+35 | +1 |
| 320-byte read | 114–115 | +27…+28 | 0 |
| 176-byte write | 89–90 | +36…+37 | 0 |
| 176-byte write | 110–111 | +10 | −3 |

At slot 120 the read conflict takes 86–87 CPU clocks and 11
BUSY polls. At slot 96 the write conflict takes 83–84 clocks and
seven polls. Its slot-112 visits take 79–80 clocks and four polls.
The independent warm cursor samples show +128 bytes for both
directions at slot 96 and +256 read / +176 write at slot 104.
The later read plateau still has a +256 cursor at slot 128,
then +320 at slot 136. These are separate SP register visits and
bound observed progress independently of the CPU miss.

From the same-page versus neighboring-page predecessor, all
24 dry same-slot pairs have overlapping Count openings. Target
entry is 6–8 CPU clocks earlier with the same-page read. The
13 pairs with equal opening halves also give 6–8 clocks.
The two pairs that additionally match the initial RI word give
7 and 8 clocks.
The predecessor returns four or five Count before the first
opening stamp. During the live read the same-slot overlapping
comparison spans −8…+1 entry clocks with no poll-count change.
During the live write it spans 0…+10 with one three-poll decrease.
Actual halves and RI observations remain available per pair.
The dry response effect and the phase-sensitive live effect
leave the exact intra-line grant sequence unresolved.

Both reference stacks complete all 716 functional visits under
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Mupen has 51 conflict entry clocks and zero BUSY polls throughout
the dense sweep. The selected Ares device objects give 46
conflict clocks, eight read polls and four write polls. For
Ares the capture uses a 3,600-field host frontend in place of
the sealed 1,100-field deadline. Its relink preserves every
device input and reproduces the archived sealed SIM1 packet
byte for byte. Both engines yield zero dry same-page entry
contrast at the sampled openings.

The maintained SIM1 profile passes all 352 visits on the same
link. All data and tag witnesses match both archived cold
packets. Its read D-miss poll counts differ by one on three
visits against each archived boot.

Scoped ROM SHA-256
`1513e56378a6daf7335c439488fcf4b52ea75e247edade7e754d9e7a23b0f42f`.
Cold raw packet SHA-256 values
`f85e0cb403fb6730681faf59c44c3d74d1a3055f78a242e6fc3bf31c883e1545`
and `ba2bef1ee8bb662889713171604f8766134e1a6cc8fa45631aa1f54cac4201f5`.
Both full landing batches complete 1,318 rows with no verdict
regressions.

## SLC1 local outgoing SP cursor

[SLC1](../rdp.md#slc1-local-cursor-during-outgoing-sp-writes)
passes 264 guarded visits on each of two direct-SC64 NTSC Expansion
Pak cold boots. Both boots and reciprocal visits agree on all 224
local register observations per boot and on all destination words.
The fixed writer offers the first DMA at IMEM `0x5f0`. The second
and third WR_LEN slots are +8 and +12. H_START is closed and
DPC stays parked.

| First bytes | First-only with second addresses staged | Pair, third addresses staged | Live third |
| --- | --- | --- | --- |
| 128 | `0x470080` at +5 through +56 | `0x470258` at every tap from +11 | `0x470400` at +13/+17, `0x470420` at +21 |
| 136 | `0x470080` at +5/+9/+13, `0x470088` at +17 | `0x470200` at +11 through +21, `0x470258` at +25 | `0x470258` at +21, `0x470400` at +25/+29, `0x470420` at +32 |

The unstaged pair exposes `0x470200` at +9 for 128 bytes and
at +13 through +24 for 136 bytes. Its first sampled second end
is +13 and +30 respectively. The inert second length leaves both
later RDRAM windows untouched. Every live third writes 32 bytes
at `0x470400`. The 128-byte predecessor delivers the third
local payload. The 136-byte predecessor delivers the first
32 bytes of the second local payload at that address.

The independent 128-byte live-third BUSY samples fall between
+24 and +32, and all FULL taps are clear. For the 136-byte
predecessor, FULL is set at +13/+20 and clear at +32. BUSY is
set at +40 and clear at +42, after the local cursor has already
reached the third end in the separate +32 visit. Each one-shot
register arm preserves the settled output of its quiet control
where available.

The +11 IRQ marker reads +73…+82 Count from release in every
hardware visit. At +14 the staged control keeps that bracket
and live third shifts both endpoints by five Count to +78…+87.
Each boot yields one four-way match with equal initial RI and
overlapping release brackets. It bounds live minus staged at
−9…+9 before the offer and −4…+14 after. The resulting
−13…+23 Count change across the offer leaves local issue
interlock time unresolved. Slots identify positions in the
installed RSP program.

Both native stacks pass 264 functional visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares matches 104/172 local cursor observations and 34/52
BUSY/FULL observations. Its 136-byte third arm remains at
`0x470258` with an untouched third destination. Mupen matches
130/172 cursor and 36/52 BUSY/FULL observations. Its +13 cursor
already reads `0x470420` at both widths and BUSY is clear at
every tap. Mupen matches all settled destination words. Both
engines report equal +11 and +14 IRQ brackets across staged
and live offers.

Scoped ROM SHA-256
`ffe0a9f0b5de6f5d07656a351f799db0a64481aabf5ef03d8ddf30392b58609b`.
Cold raw packet SHA-256 values
`fa7d85445670676b5a28107284fa137d547fecd2a6bd46e4cbca7c28b4c4f4e0`
and `5238f426238a78594dabae058b8a38a3fe6999331487ab2d83551e2b026d51d1`.
Cold Default and same-boot warm ALL each complete 1,318 rows
with no verdict changes from main. Test #395 measures 123,641
and 122,751 Count within its existing 120,000…132,000 range.

## HRE1 refill predecessor and horizontal end

[HRE1](../rdp.md#hre1-refill-predecessor-and-horizontal-end)
completes all 400 guarded visits on each of two direct-SC64 NTSC
Expansion Pak cold boots. All 232 single-load and 12 train
contrasts per boot have intersecting VI-relative opening
intervals across their arms. The intervals are derived from the
raw preceding and following VI_CURRENT samples. Across both
boots the final priming stamp leads demand opening by
4,032–4,180 Count. RI words are endpoint snapshots.

The cached demand LW remains at `0x801ea164`, reading
`0x422800`. The resident span is 2 Count throughout. With
H_START closed, the invalid-target demand takes 22–23 Count
after the `0x424800` prime and 18–19 after the `0x422810`
prime. The signed −5…−3 Count difference holds in all 24
same-visit, same-initial-RI cold pairs on each boot.

| Programmed gate | Unshifted visible excess, other-page prime | Unshifted visible excess, same-page prime | Lead 140, early minus late end |
| ---: | ---: | ---: | ---: |
| 1208 | −1…+1 | 0 | −11…−2 |
| 1256 | 0…+23 | 0 | −1…0 |
| 1264 | +15…+21 | −1…0 | +23…+24 |
| 1272 | +6…+13 | +17…+18 | +10…+15 |
| 1280 | +1…+7 | +9…+12 | +5…+9 |

The first two columns are open minus closed at each prime,
after subtracting the resident span. Matching the initial RI
word between the two cold open prime arms retains 23 of the
24 pairs per boot. In that stratum same page minus other
page is −24…−18 at gate 1264 and +1…+7 at 1272. The
+16 window also shows a prime-dependent response around
1200–1216, with wider variation between boots.

The early-end arm changes 780 to 748 while holding lead 140.
Its later excess is +23…+24 Count over closed at gate 1264,
also +23 with equal initial RI between the two cold arms on
both boots. The normal lead 108 with end 748 has its excess
earlier on some reciprocal visits at +1256. The direct
end-748/end-780 cold pairs sample different initial RI words.
The closed comparisons retain the earlier endpoint capture
and the edge brackets leave the exact initiating request open.

The five-load train begins at the same cold LW and brackets
the tail independently. At gates 1184, 1208 and 1248 the
first load's visible contrast is within one Count of zero.
The whole alternating train adds +12…+16 Count with open
VI, while the resident-tail train stays within one Count of
zero. Subtracting the resident-tail contrast from the
alternating contrast after the first close gives +12…+16
Count there. At gates 1264 and 1272 the additional tail
contrast is −1…+1, with most of the visible cost already
present at the first close. This control uses four successive
clean replacements after the first refill, at the two fixed
physical pages `0x422800` and `0x424800`.

Both selected emulators complete 400 guarded visits under
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares reproduces the absolute closed timings and gives 25 Count
for both open primes and both shifted ends across the sweep.
Its after-first train interaction is +4…+6 Count. Mupen's
single refills all take 25–26 Count, its alternating train
takes 127 Count in both beam states, and its after-first
interaction varies from −2 to +1 Count.

Scoped ROM SHA-256
`1951ff1a9b546e260936a031903d192ec0a82b9237d880a4e49d5d55cf640d71`.
Cold raw packet SHA-256 values
`826123d1bbebff5d93764e7861b55b4ff32e3999d5dca484f99b2ea6f1b1b122`
and `5cc8ec5caeb1604188ebf3465c22381b7fe39c2aedbe8370b0863ff9859a6490`.
Cold Default and same-boot warm ALL each complete 1,318 rows
with all verdicts matching main. Test #395 measures 123,648
and 122,750 Count within its existing range.

## VFW1 VI final fetch width

[VFW1](../rdp.md#vfw1-vi-final-fetch-width) passed all 672
guarded visits on each of two direct-SC64 NTSC Expansion Pak
cold boots. It also passed on the pinned ares interpreter
executable `d2caa02e195d9f90475da5e35b1c9318f58ba05f31ba864e0d6c384ee19bc50c`.
All 252 gate and width contrasts have overlapping opening
brackets and equal before/after RI words on both console boots.
The closed load takes 22–23 Count throughout on both boots.

| Programmed gate | H_END contrast | SC64 A | SC64 B | ares |
| ---: | --- | ---: | ---: | ---: |
| 2616 | 744 minus closed | +14…+15 | +14 | +5…+22 |
| 2744 | 744 minus closed | −1…+1 | 0…+1 | +5…+16 |
| 2744 | 748 minus 744 | +9…+11 | +7…+11 | −1…+1 |
| 2744 | 752 minus 748 | −2…0 | −1…+2 | 0 |
| 2864 | 748 minus 744 | −1…+1 | −1…+1 | +8…+9 |

The 748-versus-744 effect at +2744 corresponds to shared
console opening brackets within line +2733…2763 Count.
The console contrast remains within ±1 Count at every sampled
gate from +2840 through +2920. The late window in ares produces
a positive contrast, including +8…+9 at +2864. H_END 780
extends past the nominal horizontal period and changes the
earlier window too. At +2616 it is within ±1 Count of closed
on both boots, while 752 adds +12…+14. The CPU timing
locates a width-dependent contention window. It leaves the
number and addresses of individual fetches unresolved.

The physical cold-scope capture stages took 19.92 and 19.94
seconds including export. The sweep needs successive fields
to retain the beam and RI observations. This capture used the
original scope, which checked setup, aperture and data in the
ROM and reported timing in the host decoder.

Scoped ROM SHA-256
`25f1294a9040edea4ba8c583a7d1beb1619d7c71dff3b2b4199737245cc2d0a0`.
Cold raw packet SHA-256 values
`38c633c5d2d9f73423091b327ff5d630e3c77e7a6f2795122a80106c485ace09`
and `6ba1d0174572fa65fd584751c5afddfb8c15d64d9534956d49d9625eabe6054a`.
The candidate's existing HRE1 parameter also passed all 400 visits
on a separate direct-SC64 boot. Its raw packet SHA-256 is
`90a7d47eab8578e950e07b0ecafc199f3fafb37cace12fbde073c1e42ebe969e`.

## LTE1 SP local read timing edges

[LTE1](../rdp.md#lte1-local-read-timing-edges) passes 616 guarded
visits on each of two direct-SC64 NTSC Expansion Pak cold boots.
Every packet contains 308 visits in each of the two observed
initial RI strata. All 552 observer-versus-NOP contrasts per boot
pair equal initial RI and intersect in CPU release phase. Of
these, 136 live rows also have an equal-RI release-matched dry
observer and NOP at the measured control gaps. Local and backing
hashes agree across reciprocal visits and both boots for each
width and DMA state.

Each read adds the same +25…+62 Count over the live NOP where
the response is positive. Its bracket midpoint is +43.5 Count
over the complete 64-descriptor train. Each listed gap appears
in both reciprocal orders and both initial RI strata.

| Incoming width | Sampled gaps with positive BUSY and DMEM-LW contrasts | Next tested gaps with zero midpoint |
| ---: | --- | --- |
| 32 bytes | 16, 18, 20 | 21, 22, 23, 24, 26 and later |
| 200 bytes | 16, 18, 20, 22, 24, 26, 28, 32 | 36, 40, 44, 48, 52, 192 |

Gaps 4, 12, 15 and 17 have zero midpoint at both widths,
as do all measured odd gaps after 16. Gaps 29 through 31 and
33 through 35 are outside this sweep. All same-slot dry reads
and every measured ALU substitution have zero midpoint.
Subtracting the dry observer cost at matched positive gaps
preserves the +43.5 midpoint, with signed bounds +7…+80
Count. Direct BUSY-minus-LW at the delayed slots is −18…+18
Count, centered at zero. This places the added time at
specific read slots with a width-dependent trailing edge.
The tap uses an unused result. The timing bracket covers the
whole train through Cause.IP2, leaving individual incoming beats unresolved.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both selected stacks finish all 616 visits. Each reports
zero midpoint for every read, including the 88 comparisons
that are positive per hardware boot. Ares retains the
physical live NOP bracket of 14,514…14,533 Count and the dry
bracket of 14,413…14,431. Mupen's live NOP bracket is
14,500…14,518 and dry is 14,398…14,417. Both native stacks
match the settled payload and backing hashes.

Scoped ROM SHA-256
`c4abe37dad6d772378ffa2ce5f222e315472d1f1f4528012b7ee0e3dd8465a3f`.
Cold raw packet SHA-256 values
`045c42891844b90d391f19e422b7c355b57d3ed108d6414ae6289e4e8a915fab`
and `2cea8f24823ba03e5beabde95c4565ca03be03b40e1363e17bb2c1cafe2bbb4a`.
Cold Default and same-boot warm ALL complete 1,318 rows each
with all verdicts matching main. Test #395 measures 123,652
and 122,750 Count within its existing bounds.

## HRP1 horizontal refill train prefixes

[HRP1](../rdp.md#hrp1-horizontal-refill-train-prefixes)
completes 680 guarded visits on each of two direct-SC64 NTSC
Expansion Pak cold boots. The first LW remains at `0x801ea164`.
The four tail loads keep their instruction PCs and select the
two clean tags with their offsets. Odd-length prefixes leave
the `0x424800` tag and even-length prefixes leave `0x422800`.
All checksums and device guards pass. Both boots retain 340
visible-minus-closed pairs and 664 prefix or gap contrasts with
intersecting openings and first-close brackets. Of those, 329
pairs and 629 contrasts per boot also share initial RI.

| Gate | Adjacent tail, first prefix with a resolved excess | Visible minus closed after the first close |
| ---: | ---: | ---: |
| 1176 | 4 | +19…+21 |
| 1184 | 4 | +13…+14 |
| 1200 | 3 | +12…+15 |
| 1208 | 3 | +13…+20 |
| 1248 | 1 | +12…+16 |

The table uses equal-initial-RI pairs. The earlier prefixes at
those gates stay within one Count of zero. At gate 1192 the
three-replacement prefix has both zero and positive tail
samples. At gate 1248, prefixes one through four all land
within +12…+16 Count on both boots, and the first load's
visible contrast stays within ±1 Count.

The scalar path adds 8–10 Count to the closed tail in
initial-RI-matched comparisons. With the gap, gate 1184 can
show an excess with three replacements (+18…+23 in five of
eight pairs), and gate 1208 with two (+22…+24 in six of
eight). At gate 1248 the one-replacement excess drops to
+3…+6 Count. At gate 1272 the adjacent four-replacement
tail remains within ±1 Count. With the gap the same tail
adds +23 Count in seven of eight equal-RI pairs while the
first load still has a visible penalty. Gate 1264 shows
a +23 Count delayed tail in six of eight four-replacement
pairs. The prefix and gap comparisons localize the added
time after the first close. They leave the ownership and
exact timing of individual grants unresolved.

The selected Mupen stack has first and tail contrasts
within ±1 Count throughout. Ares with the selected device
objects has +2…+3 at the first load and +5…+7 in the
four-replacement tail at every sampled phase range, with
gap-minus-adjacent contrasts within ±2 Count. The locked
Ares packet frontend exhausted its 1,100-field budget.
The relink extends the host deadline and supplies the original
EEPROM seed explicitly. It replays the sealed HRE1 reference
payload byte for byte.
Both engines complete all 680 HRP1 visits under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

Scoped ROM SHA-256
`8dc0ede6bf3193421d3a64675d14b5f24d3e7449a98caf17457fb59abc97b875`.
Cold raw packet SHA-256 values
`0ab75dd84953dbbfbf6ae60f4fc7675abb0d2331d1ea7f3be07a4259d98be668`
and `a2f6ec8a0359755138e7b6d5c75500d923fb5b9afaf9ea12a2d56cd715ef1968`.
Cold Default and same-boot warm ALL complete 1,318 rows each
with every verdict matching main. Test #395 measures 123,642
and 122,750 Count within its existing bounds.

## SSE1 outgoing SP second cursor end

[SSE1](../rdp.md#sse1-outgoing-sp-second-cursor-end)
completes 268 guarded visits on each of two direct-SC64 NTSC
Expansion Pak cold boots. All 220 local cursor values and all
three settled destination windows agree across boots. Both
reciprocal visits observe the same cursor trajectory. The 16
common +8-gap cursor and payload observations per boot also
match the archived SLC1 pair.

| First bytes | Successor WR_LEN slot | First successor base sample | Last pre-end tap to first end tap | End sample relative to second offer |
| ---: | ---: | ---: | --- | ---: |
| 128 | +8 | +9 | +12 to +13 | +5 |
| 128 | +16 | +17 | +20 to +21 | +5 |
| 128 | +56 | +58 | +60 to +61 | +5 |
| 136 | +8 | +13 | +28 to +29 | +21 |
| 136 | +16 | +17 | +24 to +25 | +9 |
| 136 | +56 | +58 | +60 to +61 | +5 |

Except for the final column, the slots are relative to the
first WR_LEN at `0x5f0`. The lower edge is the last tap before
the end address appeared. The 136-byte case shows an earlier
absolute second end when the offer moves from +8 to +16.
At +56 both widths still expose the first end one slot after
the second offer. They show the second base two slots after
it. The isolated 88-byte write to `0x470200` from DMEM
`0x400` shows that base at +2 and its end `0x470258` at +3
relative to its first WR_LEN. The physical predecessor
effect varies across the two early gaps even with identical
second descriptor addresses and contents.

Each boot supplies 23 equal-initial-RI marker pairs with
overlapping CPU release apertures. At gap +8, both widths have
the same release-to-IRQ intervals, +58…+67 Count for the
pre-marker and +68…+77 for the post-marker, a signed
+1…+19 Count difference. Gap +16 spans +1…+24 Count
across width and RI cohorts. Gap +56 spans −9…+14 Count.
Those are independent markers around the two address
writes and WR_LEN. The brackets include CPU polling and
leave the exact device admission time unresolved. The
local cursor samples establish register publication slots.

Under lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
both native stacks complete all 268 guarded visits and
match all settled destination words. The selected Ares
matches 132 of 220 local values. It first exposes the
second end in the +26 tap at gap +8 for both widths, at
+25/+28 for 128/136 bytes at gap +16, and at +65 for both
widths at gap +56. Its isolated end is between +8 and +12.
Mupen matches 138 of 220 local values. Its first post-offer
sample already shows the end at every width and gap.

Scoped ROM SHA-256
`2aa64d25860a9ca564bc0030eb037dab1fcc426ac06bd9410bf380a7b9a08b36`.
Cold raw packet SHA-256 values
`a4a2f6b4740c3aa3c2da56bebb8c6bd5d5c89680d7148ca5201d8a6c1a73200b`
and `e4aff5c7287b03d73f7c129297eeef4b45004a247b7010fe99ab0573d8e3d6bb`.
Cold Default and same-boot warm ALL complete 1,318 rows each
with all verdicts matching main. Test #395 measures 123,641
and 122,750 Count within its existing bounds.

## UPR1 uncached predecessor row

[UPR1](../rdp.md#upr1-uncached-predecessor-row) completes all 64
visits on each of two direct-SC64 NTSC Expansion Pak cold boots.
The SP release, branch and return remain `0x801ea154`,
`0x801ea510` and `0x801ea518`. The new priming LW is at
`0x801ea4cc`. The measured LW and its ORI substitute share
SIE1's `0x801ea4e8` slot and Count stamps.

| Predecessor bracket | Same-page prime | Adjacent-page prime |
| --- | ---: | ---: |
| Dry LW | 17–18 Count | 21–22 Count |
| LW in the 320-byte SP read arm | 17–18 Count | 21–22 Count |
| ORI, dry and live | 1–2 Count | 1–2 Count |

The primes themselves take 21–22 Count. Per boot and SP condition,
all eight reciprocal LW pairs overlap in the release, prime and
measured predecessor openings and match the initial raw RI word.
Their adjacent-minus-same-page spread is +3…+5 Count across
both boots. The corresponding ORI spread is −1…+1 Count.
The fixed load's latency depends on the preceding page under
this geometry. This leaves RDRAM device mapping open.

Dry I-cache entry takes 46 CPU clocks after the measured same-page
LW and 47 after a page change. The ORI leaves the priming page in
place and exposes a +7…+8 CPU-clock contrast at entry. The live LW
moves the realized conflict opening and introduces a signed entry
difference of −8 clocks at slots 16/17 and −1 at slots 44/45. This
leaves SP grant order unresolved. The timing comparisons are
diagnostic. The ROM grades the functional guards and completion.

The selected reference stacks use lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Both complete 64 of 64 visits. Ares gives 18 and 22 Count in the
measured LW bracket and 1–2 for ORI. Its subsequent entry stays
at 46 CPU clocks. Mupen gives 1–2 Count in all three cases.

Scoped ROM SHA-256
`d29e051838e8f920d9ed7caf0413530131044cd319a8606d2196fcda7cf7f559`.
Cold raw packet SHA-256 values
`6f3f423fccfb660457f659ff5d14c724c858ed858f9e642db9192872b85a8d2d`
and `fdb8ace22d39ae5e0849c912843a8c53ddfb816f67f89fcdf73792940758db4f`.
Cold Default and same-boot warm ALL complete 1,318 rows each
with all verdicts matching main. Test #395 measures 123,643
and 122,759 Count with its existing bounds.

## LBP1 SP local reads at later parcels

[LBP1](../rdp.md#lbp1-sp-local-reads-at-later-parcels) passes
264 visits on each of two direct-SC64 NTSC Expansion Pak cold
boots. All 236 NOP comparisons per boot match initial RI and
have intersecting release brackets. Both boots agree on every
signed midpoint in forward and reverse order. Each delayed
cell is +43.5 Count at the midpoint over the 64-slot train.
Individual positive brackets lie within +25…+62 Count.
Neutral cells are centered at zero and lie within −19…+19.

| Transfer | Sampled delayed DMEM LW gaps |
| ---: | --- |
| 128 bytes | 32 |
| 136 bytes | 32, 35, 37 |
| 200 bytes | 28, 30, 32, then every odd gap from 35 through 45 |
| 272 bytes | 16, 30, 35, 39, 43, 47, 54, 56 |

In the 200-byte arm the second window begins at gap 35,
19 slots after the first delayed slot in LTE1. BUSY and DMEM
LW give the same midpoint at 35, 36, 39 and 40. Both dry
observers are neutral at 35 and 36. The 136-byte control
shows a short odd window, while the 128-byte control shows
only the tail of the even window. At 272 bytes, the even
delays at 54 and 56 are consistent with another restart.
The sparse 272-byte sweep uses a 512-byte destination stride
and leaves its exact window edges open.

On reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
ares and Mupen each pass 264 functional visits. Both are
centered at zero for every matched contrast. The decoder
computes signed comparisons from the raw Count observations.
The ROM grades the functional guards.

Scoped ROM SHA-256
`56e04e1eb613a387b81016564f83832d026e9e1dd3adc53d8c9394f4daf8bb21`.
Cold payload SHA-256 values
`1993ff5246917babddfed3cf091858eeacc17222b947643902f346501e7177f2`
and `3572e9aed330f94b9f5f95e21cd649b63b0c4dcf5760819dbf873982d7eb85de`.
Cold Default and same-boot warm ALL each complete 1,318 rows
with all verdicts matching main. #395 measures 123,642 Count
cold and 122,748 warm within its existing bounds.

## RFP1 CPU refill prefix during SP reads

[RFP1](../rdp.md#rfp1-cpu-refill-prefix-during-sp-reads) passes
112 visits on each of two direct-SC64 NTSC Expansion Pak cold
boots. The original CPU load group starts at installed PC
`0x801ea1e4`. The SP worker retains RD_LEN at `0x530`
and its phase-zero first-poll slot. All 152 decoded comparisons
per boot have intersecting release brackets. Of those, 120
on boot A and 122 on boot B also match the initial RI word.

The first 12 finite-prefix poll counts agree across both
orders, both boots, and quiet and bracketed visits. The 200-byte
results below use Count between the first-group opening and
the existing stamp after the sink store. The opening is
bracketed at +5…+7 Count from release.

| First-group CPU misses | First four SP poll counts, 200 bytes | CPU group Count |
| ---: | --- | ---: |
| 0 | 8, 8, 8, 8 | 9 |
| 1 | 9, 8, 8, 8 | 30–31 |
| 2 | 13, 8, 8, 8 | 60 |
| 3 | 13, 8, 8, 8 | 84–85 |
| 4 | 13, 9, 8, 8 | 106 |
| 8 | 13, 13, 13, 8 | 211–212 |

For the 32-byte arm the first descriptor remains at five
polls. The second goes from four to five at two misses and
to seven at three misses. Eight misses also move descriptors
three and four to six. The shorter worker therefore changes
the ordinal exposed by the same CPU prefix.

The sustained 200-byte quiet control reproduces the original
first 12 polls in all eight visits. Six finish at 802 polls
and 184 CPU loads. Two reverse-order visits on boot B diverge
starting at zero-based descriptor 24 and finish at 772 polls
and 176 loads. The bracketed sustained control first diverges
at zero-based descriptor 3 and finishes at 773 polls and 176
loads. Its first-group duration is 211–212 Count. The quiet
control supplies the original sustained poll sequence.
Finite prefixes use different words within the original two
conflicting cache lines to terminate the first sequence.

Ares and Mupen under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
each pass all 112 functional visits. The 200-byte poll count
stays at five per descriptor on selected Ares and one on
selected Mupen. The second-miss group measures 52–53 and 56
Count respectively, against 60 on the console. Timing
comparisons remain diagnostic.

Scoped ROM SHA-256
`60379f8259508f430fe9074658dbca5ecda9f873c7447f01784e9c4c1f24abea`.
Cold raw packet SHA-256 values
`1cd4b5d61475efc28cab1c6dbbd4a42b8ecc21a9771cec2dff07d012eea1abf3`
and `a68d2fd45dbe92150125751d31500c1b0abcd0d9082f3add96a80c538374a614`.
Cold Default and same-boot warm ALL each pass 1,318 rows
with all verdicts matching main. #395 measures 123,642 Count
cold and 122,750 Count warm within its existing bounds.

## RFH1 first CPU refill and SP page handoff

[RFH1](../rdp.md#rfh1-first-cpu-refill-and-sp-page-handoff)
passes all 368 visits on each of two direct-SC64 NTSC Expansion
Pak cold boots. Both boots reproduce the same four poll counts
in every phase, placement and reciprocal order. The first CPU
LW stays at `0x801ea1e4` and RSP RD_LEN and BUSY at
`0x530` and `0x544`.

The first CPU group opens +5…+7 Count after release in the
direct arm, +6…+8 with the zero-NOP route, and +10…+12 with
eight NOPs. All 760 comparisons per boot overlap in release.
Of those, 688 on boot A and 689 on boot B also match initial RI.

| Read bytes | CPU misses | Routed NOP transition | BUSY polls affected |
| ---: | ---: | --- | --- |
| 200 | 1 | 3 → 4 | Descriptor 1 gains one, 9 → 10 |
| 200 | 2 | 6 → 7 | Descriptor 1 gains one, 13 → 14 |
| 32 | 2 | 0 → 1 | Descriptor 1 gains one, 5 → 6 |
| 32 | 3 | 0 → 1 | Descriptors 1 and 2 move from 5,7 to 6,6 |
| 32 | 3 | 6 → 7 | Descriptor 2 returns to seven |

The first two poll counts follow the same phase transitions
for both source placements. Moving the alternation from
`0x460040` / `0x460440` to `0x460040` / `0x460c40`
adds one poll at each of descriptors three and four in the
32-byte arms. All four 200-byte poll counts agree across the
two placements. The dry arms keep one clear poll per slot.
In the matched dry-anchored comparisons the two-miss 200-byte
CPU group is +8…+9 Count slower live. The one-miss arm is
−1…+1 and the two 32-byte arms are +2…+4 Count across boots.
The phase effects and later page contrast remain separate
from any estimate of the first external grant.

Selected ares and Mupen pass all 368 guards under reference
lock `071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Ares uses five polls throughout the 200-byte live arms and
one in the 32-byte arms. Mupen reports one throughout.
Neither shows the phase or page contrasts in these packets.

Scoped ROM SHA-256
`056d7bf0e5c597a8e47e63edf8bdeb7f0e9de77262229c260b837335e637bf8e`.
Cold payload SHA-256 values
`0a39b7aa8e40b6284e0bb4f9f07e2a4bdf0feb9384761b359715a846cfb91ecd`
and `be93ef0ddb8815a79d448e4f42050253652b40b9e29ba9e8a69182ce1c40b0c5`.
Cold Default and same-boot warm ALL each pass 1,318 rows
with all verdicts matching main. #395 measures 123,653 Count
cold and 122,751 Count warm within its existing bounds.

## SPA1 outgoing SP address staging phase

[SPA1](../rdp.md#spa1-outgoing-sp-address-staging-phase)
passes all 258 visits on each of two direct-SC64 NTSC
Expansion Pak cold boots. All 154 local cursor taps and
settled backing words agree across boots. The installed
CPU release and IRQ sampler are at `0x801ea0cc` and
`0x801ea174`, as in SSE1. The launch uses halfline 192 with
H_START closed. The table gives
the first sampled slot of the final run of terminal cursor
values at `0x470258`, relative to the 88-byte WR_LEN.

| Preceding write and gap | Adjacent address pair | One slot earlier | Two slots earlier |
| --- | ---: | ---: | ---: |
| Isolated 88 bytes | +5 | +5 | +5 |
| 128 bytes, +56 | +5 | +5 | +5 |
| 136 bytes, +56 | +5 | +5 | +5 |
| 136 bytes, +16 | +9 | +11 | +11 |

In the normalized isolated arms the +1 tap also returns
`0x470258`, followed by `0x470200` at +2 through +4.
The original isolated SSE1 anchor uses its original SIG0
and SIG1 slots and reads base at +2 and end at +3. Its
signal schedule differs from the normalized isolated arms.

The late successor still shows the precursor end at +1 and
the successor base at +2 through +4 with all three address
placements. With a 136-byte predecessor and the +16 offer,
advancing the staging pair moves the terminal sample from
absolute +25 to +27 with the WR_LEN instruction fixed at
`0x630`. At the same initial RI and overlapping release, the
+2 IRQ bracket shifts from +78…+87 to +73…+82 Count after
release. These overlapping brackets leave internal WR_LEN
acceptance and backing publication unresolved.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
selected ares and Mupen both pass all 258 functional visits.
Ares shows the end at +12 in all early-successor visits and
keeps the base through the last +6 cuts in the isolated
and late cases. Mupen already shows the end at the first
sample of each arm. Both engines keep their cursor sequence
constant across the three address placements.

Scoped ROM SHA-256
`dec3328de84128b2692b3ab069ad065e5f9e95e443ad25cf6a05f3d759561659`.
Cold payload SHA-256 values
`68e2814a02e8cfc2a7d559acfec32b323694b9ec45d24a54de642e36dbb8faa0`
and `d639db8fb90af536b526136279ba0a8da5231c0cb68dc2e5069093b95edb19b8`.
Cold Default and same-boot warm ALL each pass 1,318 rows
with every verdict matching main. #395 measures 123,652
Count cold and 122,745 Count warm within its existing bounds.

## PIE1 primed instruction refill edges

[PIE1](../rdp.md#pie1-primed-instruction-refill-edges) passes 396
visits on each of two direct-SC64 NTSC Expansion Pak cold boots.
Both boots match the UPR1 installed layout and functional
witnesses at all 64 common anchors. The predecessor PC remains
`0x801ea4e8`, with the branch at `0x801ea510` and the same
physical target and warmed next line as UPR1.

The live same-page LW branch-to-entry interval decreases
from 86 CPU clocks at slot 16 to 65 at slot 38 in three-clock
steps. At slot 39 it jumps to 91 clocks in all four reciprocal
visits while both sides read 11 SP polls and the preceding LW
remains at 17–18 Count. With ORI, entry jumps from 46 to 88 CPU
clocks at slot 47 on boot A and 48 on boot B, with 10 → 11 SP
polls. The ORI transition has intersecting Count apertures and
the prime remains at 21–22 Count.

Across both boots, 88 LW/ORI pairs share release and opening
brackets, the same Count offset from the release high stamp,
the observed opening half, and initial RI. LW minus ORI entry
is +0…+1 CPU clocks and SP poll counts agree in every pair.
Live-minus-dry LW entry is +31…+45 clocks under the same
matching rule. Live same-page minus adjacent-page LW entry
is −1…+1 clock in those matched openings. These joins
discriminate the branch-entry hold from the prior LSU response.
They leave the individual I-line half grants unobserved.

The later live LW transition at slots 60–61 increases the
predecessor from 17–18 to 38–39 Count while entry falls from
91 to 80 clocks. At reverse slot 62 both boots retain a distinct
prime of 47 Count, a prior LW of 29 Count, an opening at
+128…+131 Count from release, 54 entry clocks and 15 SP polls.
PIE1 uses its own opening budget to retain that late aperture.
UPR1 keeps its original budget and named profile.

Selected ares and Mupen each complete all 396 visits under
reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
The selected ares keeps all live same-page entries at 46 CPU
clocks and the selected Mupen keeps them at 51. The steps remain
diagnostic.

Scoped ROM SHA-256
`01ce972ba46c2bd0694f057ac35fb242e0f76b07e55a884767a84a4f81307ba4`.
Cold payload SHA-256 values
`603156a5bf1aaefb4e9557820de6345ab6ff8041a64bddd8f867edb4f49d33e1`
and `349dd3e17148981aee19bd90a4a0b472d72596bfdf716049fa4d904a49c1d077`.
Cold Default and same-boot warm ALL each pass 1,318 rows
with all verdicts matching main. #395 measures 123,640 Count
cold and 122,753 Count warm within the original bounds.

## SVW1 outgoing SP write phase under scanout

[SVW1](../rdp.md#svw1-sp-write-phase-under-scanout) passes all
132 visits on each of two direct-SC64 NTSC Expansion Pak cold
boots. The closed and normal visible quiet cases preserve the
SDC2 layout and settled witnesses at all 24 common arms per
boot. Each comparison below has intersecting END and HALT
release brackets.

| Clean outgoing write | First changed BUSY ordinal group, normal vs closed | First changed group, shifted vs closed | Quiet normal-minus-closed at group 8 |
| --- | ---: | ---: | --- |
| 8 bytes | 3, polls 4 → 7 | 2, polls 3 → 6 | −145…+282 Count and 0 loads |
| 176 bytes | 2, polls 11 → 16…18 | 1, polls 11 → 19 | +58…+534 Count and +8 loads |

The quiet 8-byte prefix at group 16 still spans zero
through both scanout contrasts. At 64 groups its normal
visible contrast is +94…+705 Count and +0…+8 loads. The
176-byte normal visible contrast is positive by group 8
and reaches +416…+1,321 Count and +8…+24 loads at 64 groups.
The equal-width shifted window moves the first observed BUSY
change one group earlier in each width. The measured first CPU
group opens +5…+7 Count across the crossed conditions.
The 8-byte clean first group takes 187 Count closed, 200–201
visible and 221–224 shifted. The 176-byte clean first group
takes 215–216, 217–260 and 232–241 Count respectively. Warm
first groups take 9 Count. The quiet split 88+88 holdout
takes fewer Count and completes fewer clean CPU loads than
the paired 176-byte descriptor in all three windows.

Both observers retain their quiet controls. Of 48 poll-trace
pairs, 42 SP completion differences include zero and 30 have
the same CPU load count. Of 48 CPU-first pairs, 42 include
zero and 28 have the same load count. This bounds the observed
effect of the measurement path and reciprocal phase variation.
The first changed ordinal is a measurement of the BUSY loop.
The individual DMA grant times remain unresolved.

Selected ares and Mupen under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
each pass all 132 functional visits. Ares adds one BUSY poll
starting at group 1 in both nonzero H_START windows for each
width, with the same ordinal in every group. Mupen records one
poll per group throughout. Neither selected engine reproduces
the hardware's first-changed-group pattern.

Scoped ROM SHA-256
`e492ae4391d6985d7f7e16ec189bce2cfbe955d7bb8c21da22c2f456725c522b`.
Cold payload SHA-256 values
`254ac2a8f83c9629e988ea183173d54ff2f2ef83cda821e8cc5ed6f5d00f6a55`
and `105e759f786ffad54adc513d175fa791faa24e4513cb7b8808c66dd9646446ea`.
Cold Default and same-boot warm ALL each pass 1,318 rows
with all verdicts matching main. #395 measures 123,654 Count
cold and 122,746 Count warm within its original bounds.

## MCR1 mixed CPU refills during queued draws

[MCR1](../rdp.md#mcr1-mixed-cpu-refills-during-queued-draws)
passes all 96 visits on each of two direct-SC64 NTSC Expansion
Pak cold boots. #1534 owns its overlay, including the sampled
CPU image. The RSP stays halted. The list uses 16 wide opcode 0E draws with
force blending, image reads and descending primitive depth
at the physical planes `0x508000` and `0x3c8000`. The
draw writes exactly 21,504 color and 21,504 depth pixels per
visit. All NOP cases preserve both cleared planes.

The 64-iteration work opens +49,154…+49,158 Count from the
measured END bracket in the live visits. The longest sampled CPU body
takes 5,861 Count. Every live visit keeps CURRENT below END,
busy asserted and raw MI.DP clear across the measured body.
The NOP FullSync is acknowledged before timing.
Across both boots, visible live-minus-NOP totals are −1…0 Count for
resident work, +107…+169 for I-only, +405…+497 for clean D-only, +394…+464
for dirty D-only, +406…+483 for mixed clean and +792…+910 for mixed dirty.

The mixed interaction subtracts the I-only and corresponding
D-only costs and adds the resident cost, then subtracts the
same quantity on the NOP list. These reciprocal cohorts have
overlapping END and CPU-open brackets and equal opening beam.

| Scanout | LW-to-I spacing | Mixed clean interaction | Mixed dirty interaction |
| --- | ---: | ---: | ---: |
| Closed | 4 instructions | −44…+2 Count | −152…−113 Count |
| Closed | 18 instructions | −110…−90 Count | +28…+83 Count |
| Visible | 4 instructions | −186…−96 Count | +258…+394 Count |
| Visible | 18 instructions | −196…−116 Count | +195…+264 Count |

The initial RI word also matches for boot B close spacing (8 combinations, +275…+297 Count).

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
ares with the archived IFR1 long host-capture frontend
completes all 96 visits. Its visible mixed dirty interaction is
−1…+1 Count across both spacings. Mupen completes all 96 visits
and preserves the payloads. Its 48 live visits already show a
terminal CURRENT and pending MI.DP at the CPU opening, so
those CPU durations remain outside the requested draw aperture.

Scoped ROM SHA-256
`53d4243c181d41902dbe7ed1adaba4611b8045609af34ed8fb041e31547eef56`.
Cold payload SHA-256 values
`993ebf1a74e0d09095118c04272009436d6b9c47069478fe79498e5c6686021d`
and `498fd7f651c0b903e7c8897016c4f8639d7f16e64db8afb93528e06cc3187bc0`.

Cold Default and same-boot warm ALL each pass all 1,319
rows with identical inherited verdicts. #395 measures
123,581 Count cold and 122,813 Count warm within its original bounds.

### #1153 END schedule stack placement

The first MCR1 integration ROM failed #1153 in both full batches.
The current main passed both in the same direct-console lease. The
candidate retained the existing commands, sample addresses, 498-slot
schedule, and render/IRQ witnesses. The three dense arms were late in
fetch or DP timing. The executable instruction words at the original
schedule PC were identical between the candidate and current main.

A reciprocal diagnostic moved only the timed stack between tops
`0x80277000` and `0x8027a0d0`, with the same schedule code, record
and offer table. With the second stack, the repeatedly accessed
schedule spill line aliases the live record's cached DP-edge line.
The raw DP bracket moved later by 8,551–8,824 Count across all six dense
pairs. The functional witnesses held. The test now uses a fixed stack
within `0x80276c00–0x80276fff`, disjoint in D-cache indices from the
live record at `0x80276000` and table at `0x80277000`. The original
timing bounds and report fields are retained.

The reciprocal diagnostic ROM SHA-256 is
`a481f0a5f8e7cd619b2e8782e9a38086fd8540304c5d22905d1d2a00cd84ddcd`.

## DWC1 dirty refill during an outgoing SP continuation

[DWC1](../rdp.md#dwc1-dirty-refill-during-an-outgoing-sp-continuation)
passes 570/570 visits on each of two original NTSC cold boots
over direct SummerCart64. All variants keep H_START zero and
DPC parked. The fixed CPU demand and successor PCs are
`0x801ea394` and `0x801ea3a4`. The RSP offer stays at IMEM
`0x5d8`, with destination `0x460000` and local source
`0x400`.

In same-beam pairs with overlapping launch and demand brackets
and the same initial RI word, the warm-successor 176-byte
arms at sled slots 48 and 64 add +3 positive BUSY polls
when the demand replaces a dirty line. The 128-byte control
at those slots changes by 0 polls. The CPU opens
at +26…+37 Count after release in the split pairs. Its
refill changes by −1…+1 Count, and the signed RSP IRQ
difference is +6…+29 Count. Independent cursor visits consistently
show +128 bytes by slot 88 and +176 by slot 112.
At the slots where every independent cursor sample reads +128,
the warm-successor BUSY contrast is 0 polls.

The immediate uncached victim read returns the new word in
228/228 dirty ordered visits across the two boots. Its signed
dirty penalty is +6…+8 Count dry, +5…+25 with
128 bytes and +6…+40 with 176 bytes. At the two early slots,
subtracting the single-parcel dirty contrast from the split
contrast gives −4…+17 Count at slot 48 and
+15 Count at slot 64. At slots 88–92, the
ordered-read split-minus-single BUSY contrast is −3 polls,
compared with zero for the warm successor. The exact order
of RDRAM grants remains unresolved by the public cursor and
IRQ witnesses.

Both selected engines pass all 570 functional visits. Ares and
Mupen give zero extra early BUSY polls for the warm successor
and at most one Count of ordered-read contrast at those early
openings. Their cursor values and absolute timings are retained.

Scoped ROM SHA-256
`85aadf3d3fe9c336919458eabcb382a540b6a5b3b7499a564849eb9f28f91d25`.
Cold payload SHA-256 values
`47274c6fa10f9d5fc9de6f0b656b2069f4e1dfa698e841dd2761c3dd0ad776e7` and
`ec0e215b2277f8d8b973306f5698d406dfcf6366ff02fcd624d4b151ec175f89`.

Cold Default and warm ALL pass all 1,320 rows with unchanged
inherited verdicts. #395 measures 123,659 Count cold and
122,776 warm. #1153 passes in both batches.

## TLP1 two uncached loads across SP read parcels

[TLP1](../rdp.md#tlp1-two-uncached-loads-across-sp-read-parcels)
passes all 468 visits on each of two cold direct-SC64 NTSC
boots. The release, prime and second load PCs remain
`0x801ea154`, `0x801ea4cc`, and `0x801ea4e8`. Both
boots pass the installed I-cache tag census on every visit.
The 320-byte two-LW opening brackets span +24 to +93 Count.
In the original PIE1 arm 92, both reverse visits measured
47 Count for the prime at +46…49. A report store aliases the
cached pointer at `0x801eb0d0` and shifts that reverse opening
by 20 Count relative to its forward visit. The archived
visit therefore includes a pointer refill ahead of the first
Count stamp. The first TLP1 build reproduced that report-index effect on four rows.
The repaired sampler warms the pointer at the beam edge
before the release gate. The four late openings disappear
while the programmed sweep still covers the delayed-prime
region. In both repaired captures the release-high-to-prime
interval exceeds the programmed NOP duration by 2–3 Count
in every visit. The installed PCs and the original PIE1 arms
are retained.

| Two-LW arm | Prime opening after release | Prime Count | Second Count | Entry CPU clocks | Positive SP BUSY polls |
| --- | ---: | ---: | ---: | ---: | ---: |
| Slot 106, 320 bytes | 47…51 | 21…22 | 28…29 | 80 | 13 |
| Slot 108, dry | 48…52 | 22 | 18 | 46 | 0 |
| Slot 108, 128 bytes | 48…52 | 38…39 | 17…18 | 46 | 5 |
| Slot 108, 320 bytes | 48…52 | 38…39 | 28…29 | 53…54 | 14 |
| Slot 136, 320 bytes | 62…66 | 38…39 | 24 | 46…47 | 11 |
| Slot 168, 320 bytes | 78…82 | 32 | 17…18 | 46 | 8 |
| Slot 108, selected ares, 320 bytes | 48…52 | 22 | 33 | 46 | 10 |
| Slot 108, selected Mupen, 320 bytes | 48…52 | 1…2 | 1…2 | 51 | 0 |

At slot 108 the first-load hold appears in both live lengths.
The 4 pairs with intersecting first openings and
the same initial RI show a 320-minus-128 difference of
−1…1 Count in the first response,
+10…+12 Count in the second response and
+9 BUSY polls. The independent 320-byte cursor visits
at this slot read 128 bytes, and the separate
DMEM read returns the new last word of the first parcel in
4/4 visits after 58…59 Count.
The DMEM issue bracket and returned word bracket publication
through that port. Exact internal parcel grant times remain
unresolved. The timing comparisons are diagnostic.

The selected ares and Mupen stacks each pass 468 functional
visits under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
The raw replay includes all realized openings, the ORI arms,
and independent local and cursor samples.

Scoped ROM SHA-256
`8b145ce4fc303eeb8993f9ff1d994020b35cd93a385eecaf60727adeca2f41ac`.
Cold payload SHA-256 values
`423b1ad942485b49ae13ea52a732d261a9e1492414e312915939e0888a286902` and
`22871dc4d48df30b0cc54bba6b3dc65cf7529b9447374f5333ece5656a3b289e`.

Final cold Default and same-boot warm ALL pass all 1,321
rows with matching inherited verdicts. #395 measures 123,642
Count cold and 122,746 warm. #1153 passes both batches.

## STR1 tiny incoming SP rows under CPU pressure

[STR1](../rdp.md#str1-tiny-incoming-sp-rows-under-cpu-pressure) passed
80/80 visits on each of two independent direct SummerCart64 cold boots
with NTSC, an Expansion Pak and four neutral controllers.
The exact scoped ROM SHA-256 is
`89a97f1f60b870647262fdfdd7263b8a1677a435dc82374e5865aac5697ecb31`.
The archive keyed by that hash includes both cold packets, the exact
reference identities, and phase-paired signed readings.

The original RWS1 CPU and RSP templates keep their link addresses and
bytes. STR1 copies those same templates from its own overlay and
installs them at the original runtime addresses. The only worker edits
select the same-page alternating address sequence and the dry arm's
inert DMA offer, as in the existing RWS1/RWP1 controls. The source
sequence stays within one 2 KiB page throughout the 64 timed rows.

With H_START closed and the DPC parked, warm CPU results are in the
following bands. The refill contrast subtracts the warm DMA-minus-dry
interval from the clean-refill DMA-minus-dry interval at intersecting
END and HALT-release apertures. The decoder retains the raw RI words
for each of the four reciprocal comparisons per width.

| Bytes | Warm DMA Count | Warm DMA minus dry Count | Additional refill contrast in Count |
| ---: | ---: | ---: | ---: |
| 8 | 2,421…2,440 | +996…+1,034 | +380…+843 |
| 16 | 2,407…2,439 | +983…+1,032 | +382…+828 |
| 32 | 2,421…2,440 | +996…+1,034 | +474…+901 |
| 48 | 2,407…2,439 | +982…+1,032 | +485…+924 |

Poll four is the warm first-clear ordinal in 248–252 of 256
observations per width. The warm 8-minus-32-byte completion bracket
is -19…+19 Count. The 8-byte clean-refill arms complete 120
dependent CPU loads through the SP interrupt, compared with 1,344
in warm arms. The inherited CPU sampler uses one store to a resident
sink per eight loads. Its Count endpoint includes the polling and
that foreground work. The first-clear ordinals retain the distinct
local observation.

For the open-H_START 8-byte train with clean refills, the read-minus-dry
contrast is +2,023…+2,339 Count at terminal CURRENT and +1,876…+2,694
Count at raw MI.DP. The 32-byte control gives +1,741…+2,314 and
+1,878…+2,578 Count, respectively. The clean-refill 8-minus-32 raw MI.DP
contrast spans -352…+469 Count. The SP observations precede
terminal CURRENT in the physical draw visits. These intervals measure the effect
of the coupled workload. They leave the individual bus grant order and
the service displaced by one isolated descriptor unresolved.

Both selected engines, under SM64 reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
completed all 80 functional visits and missed the timing grade.
Ares returns poll four at 8, 16 and 48 bytes and poll one at 32 bytes
with the beam closed and CPU warm. Mupen returns poll one at all four
widths. With the active draw and clean refills, both engines' 8-byte
read-minus-dry raw MI.DP intervals span zero.

The integrated ROM from `998b5c05` on `586b5fbd` has SHA-256
`3f50c5ab724ded427fa6403292ba43d0a34416dd625038e8b54b466c7b32df26`.
Cold Default and same-boot warm `ALL` each completed 1,326 rows with
zero failures and 251 expected skips. All inherited verdicts matched
the published baseline. The host suite ran 165 tests with nine
optional optical skips.

## QDR1 CPU refill across queued draws

[QDR1](../rdp.md#qdr1-cpu-refill-across-queued-draws) completed 572 visits
on each of two independent direct SummerCart64 NTSC boots with an Expansion
Pak and four neutral controllers. The calibration scope ROM SHA-256 is
`de8a4ff32223195cf46c7eb1741bdb63296813778ae7364005b3c705d830212e`.
The addressed request SHA-256 is
`72d68743e60e5e6886d592725aa6db6ff7662d6955fcb69f9151df2641e102c8`.
The two raw QDR1 packets are
`6e440847fb3fde38f45b6c8ab81eeb6d51cd287c26ed2d491d42a91eb9ef70b0` and
`242c163f315c6792b410b9639dc4821b08854332cafdb033796a91f99950977a`.
Both preserve the CPU payload and tag checks, the expected pixel counts
and guards, the parked SP and the raw MI acknowledgment.

The timing body and close stamp fit on the I-cache line at `0x801ea180`.
The LW is at `0x801ea194` and the END store is at `0x801ea150`.
Both boots share a +580…609 Count END opening relative to the bracketed
VI halfline-192 transition. Each boot has 66 quiet CPU quartets with
intersecting openings across both CPU treatments and both successor
treatments. Warm reads take 2 Count, and clean refills take 22…52 Count.
The post-draw color hashes are `5fa9c3c5` with the successor masked and
`749103c5` with both drawn. The no-Z depth hash is `ce989dc5` in both.

Independent CURRENT observations put terminal fetch at +104…188 Count.
The successor's first sampled row transitions at +9332…9367 and
+9332…9369 on boot A, and +9332…9367 and +9332…9337 on boot B,
in forward and reverse order respectively. In the reverse boot-B visit
the +9320-gated refill opens at +9323…9325 and returns at +9346…9348.
That spans the independently sampled successor window with matching
END aperture and pre-launch RI word. The same gate's interaction
`(refill − warm) both draws − (refill − warm) masked` is 0 and +8
on boot A and +2 and 0 on boot B. The predecessor's late marker
does not yield a monotone bound in two of the four visits. This records
the public pixel crossover while leaving the exact raster issue edge
and grant ownership unresolved.

In all uncensored hardware quartets the four-load raw MI.DP interaction
spans zero. Polling begins after the CPU train. Several later masked
arms already have MI.DP pending at their first poll and retain those
left-censored observations. Terminal CURRENT and raw MI.DP are recorded
independently. On the scored ROM, eleven clean refills intersect
their independent successor windows. Whole-window straddling was
observed in calibration only. The ROM grade uses an 80…250 Count
terminal CURRENT window and a +9200…9550 Count successor publication
window. Each
individual pixel sample supplies a one-sided constraint. The signed CPU
and IRQ interactions stay as measured intervals.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
the pinned Mupen stack and ares device objects complete all 572
functional visits. Both return zero in all 66 matched single-load
interactions. Mupen exposes the successor by +8886 and ares still reads
the clear word after +9732. With the early four-load train, both engines
assert raw MI.DP about 1,000 Count before hardware in the two-draw arm.
The exact ares executable exhausts its 1,100-field packet capture before
the guest completes. A host-only relink at 2,200 fields completes the
same ROM with the original device objects and reproduces the shorter
pilot packet byte for byte.

### Scored integrated qualification

The scored scope ROM SHA-256 is
`94906ca6d8d8afbec3bd63f5bf68c36f7a6f26436c2fda25b6165a488ea99452`. Its two cold packets
`12d905cb0e08ce087b3e06faffaee9d712cf86c4f9adf653690ac91d4ad17add` and
`f474dbf375213831a4174ca4ef178a28b2060be16c5b222b8ad60b1cae9de9b3`
pass both the functional and timing verdicts. On that exact ROM the
reference stacks preserve the functional witnesses and miss timing.
The worst deviations are -314 Count in Mupen and
+182 Count in ares with the extended packet host.

The integrated ROM from `f0fc34eb` has SHA-256
`5ab8865cfe368666ab6674b3e6970efc7cd90dafbc083a9d152b3bb39a6f8eb2`.
Cold Default and same-boot warm `ALL` both complete 1,327 rows with
zero failures and 252 expected skips. Every inherited verdict
matches the baseline. The host suite runs 165 tests with nine optional
optical skips.

## SMP1 incoming SP rows into DMEM and IMEM

[SMP1](../rdp.md#smp1-incoming-sp-rows-into-dmem-and-imem) passes all 88
functional and timing visits on each of two independent direct NTSC
SummerCart64 boots with an Expansion Pak and four neutral controllers.
The scoped ROM is
`bdb1398678554eb5ae7e61722e98005689aba0f77cd5d69b6112e63709453de8`.
The addressed request SHA-256 is
`0f3294546501e826b4c7fc8a23e192e786a74e74b381df1bf4e34592dd05cedf`.
The cold raw packets are
`aa3dc9097390b2f97c66ee0f27980703d104c716c057a0d38ea04cd1a006e153`
and `661711e210f4ed35f46110620d91d4be394d2cc164abe6b4555d1f8daf73129f`.

The sampler uses the RWS1 image at `0x801ea000` and the original
dependent LW group at `0x801ea1e4`. The resident RSP worker at
`0x500` uses RD_LEN at `0x530` and BUSY at `0x544`. Both targets
start at local offset `0x800`. The source locations `0x460040` and
`0x460440` contain all 544 bytes within the same 2 KiB page. The
closed-beam visits share END at +580…611 Count and HALT release at
+1157…1188 from the halfline-192 edge bracket. The raw packets retain
the initial and settled RI samples. Individual contrasts may have
different initial RI words.

With warm CPU reads, the dry-adjusted 408-byte IMEM-minus-DMEM
release-to-IRQ contrast is +137…+269 Count across the four reciprocal
cohorts. Two reverse visits with the same initial RI word give
+137…+211 and +139…+209. Their CPU sampler completes 96 more loads.
Across all four cohorts IMEM reaches 441–453 fewer BUSY polls in the
64-row train. The 544-byte warm destination contrast spans −7…+92
Count across cohorts. The clean-refill destination intervals for both
widths span zero. The 408-byte clean-minus-warm pressure contrast
after subtracting dry is +3325…+4005 Count for DMEM and +3135…+3779
for IMEM. The 320-byte DMEM anchor gives +2632…+3048 Count.

In the open-H_START mapped-draw companion, both 408-byte targets
delay raw MI.DP relative to their corresponding dry arms. With warm
CPU reads the individual intervals fall between +3705 and +4297
Count. With clean CPU refills they lie between +9195 and +9785 Count.
The destination interaction differs across reciprocal orders, and the
terminal CURRENT and raw MI.DP visits remain independent. The SP
completion contrast and per-row BUSY ordinals establish a local
destination timing effect. They leave the precise grant and local port
sequence unresolved.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both pinned native stacks pass all 88 functional visits. The measured
closed-beam 408-byte destination contrasts and the individual raw
MI.DP displacement intervals span zero. The worst ROM timing misses
are −3265 Count in ares and −3478 Count in Mupen. The original STR1
overlay remains byte-identical to main at SHA-256
`74c574a5bc4d0c6bbeca2dfea5bed66bbd8a0b4196ed1477a2a5f17eea888e7d`.

The integrated ROM from `d3ad2388` has SHA-256
`20d0654f54a91d9b5aba34edff6d7335c0b0ed00af2de2072e1bf43c348497e1`.
Cold Default and same-boot warm `ALL` each complete 1,328 rows with zero
failures and 253 expected skips. Every inherited verdict matches the
baseline. The host suite passed 165 tests with nine optional optical
skips. The shared scaffold commit also builds separately with identical
loaded bytes to the baseline apart from the displayed revision.

## DSW2 moving depth span widths

[DSW2](../rdp.md#dsw2-moving-depth-span-widths) passes all 128 visits
on each of two independent direct SummerCart64 boots with an NTSC
Expansion Pak and four neutral controllers. The exact request is
`aa228dbfce843ada345571fbf044303d6ad454214a8cde1917fb95e31cf119cd`.
The scoped ROM SHA-256 is
`4d19d6e73355848500bdb628b6736621740dfd99d35e6435263cf7d74d1fb943`.
The two raw packets are
`755ec43f05e3dddf1a26673551cffe1f17f581a31a013dce420f31daa999e2a4` and
`b3ee02ce7e25fbb3f202053837b2d3c8c148f81e300386dfc238c0bce81df61d`.

The DSW1 sampler body is byte-identical at scratch address
`0x801ea000`. Its 32 reciprocal profiles share the measured
+580…611 Count aperture from the halfline-192 edge. Passing bands
paint and update Z on 12 or 16 stationary pixels, one extra pixel
per row at an advance of one, and three extra at an advance of
four. The far and near histories retain identical command hashes.
The taper writes 32 passing rows or the 16 alternating passing
rows. Per-visit output masks, final Z, full color and depth hashes,
memory guards, RI words and raw acknowledgement are retained.

The stationary 12-to-16 step costs +10,263…+10,857 Count passing
and +11,512…+11,814 rejected at raw MI.DP. At 12 pixels the X+1
stationary contrast lies in −105…+201, although the rows move from
three to four touched qwords. Both 12-pixel moving bands also touch
four qwords per row. Their passing residuals against the stationary
four-qword anchor are +8,537…+8,840 for the one-pixel step and
+7,384…+7,593 for the four-pixel step. The mid-list CURRENT
residuals are already +3,061…+3,470 and +2,672…+2,894.

At 16 pixels the stationary X+1 passing contrast is +4,313…+4,713
at raw MI.DP. For the four-pixel moving step, passing costs
+663…+1,257 Count and rejection saves 3,546–3,847 Count against
their aligned stationary controls. Alternating rejection in the
32-row taper saves 6,905–7,208 Count. The stationary row weights
leave sizeable residuals under both nominal and swept coverage.
Any service rule needs information beyond the number of geometric
qwords each row touches. The packet leaves the internal RDRAM
requests and their order unresolved.

The Mupen reference and the ares reference device objects preserve
all 128 command hashes, settled hashes, and row masks. Their worst
timing misses are −7,702 and −7,690 Count respectively. The ares
selected packet frontend stops at its fixed budget. DSW2 uses
the previously verified DSW1 extended host with the same selected
device objects, under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.

The integrated ROM from `8464e0af` has SHA-256
`5fa78b1bfb5188a8216ddd2af041bcc5906217cc7cef07365fccba7c81bd549d`.
Cold Default and same-boot warm `ALL` each pass 1,329 rows with
254 expected skips and no inherited verdict changes. The host suite
ran 165 tests with nine optional optical skips. The shared header
commit builds independently with identical loaded bytes to main
apart from the displayed revision.

## LCP2 LoadBlock joint cadence

[LCP2](../rdp.md#lcp2-loadblock-joint-cadence) passes all 192 visits
on each of two independent direct SummerCart64 NTSC Expansion Pak
boots. The addressed request SHA-256 is
`f578dc8c7d47e215b5d44a94955ffa6fc66bf95490c2374b7363499887106e68`.
The scored cartridge is
`dda52170a8edcacd4c3ef3cb5b66349d6d385fff4f34d75291dbf1351ca145b5`
and the two raw packets are
`09f89b6d2349fa94ed54ac28a9a2e075c3419f9a207e5604b16cccefb38ad2d0` and
`908ca64d503e9036c8f05e8de5066e8b3366c30a9b398037862cf257113cba6d`.

The commands start at `0x227800`, the compact texture at `0x57d1c8`,
and the CPU demand group at `0x801ea16c`. Both boots share
+578…608 Count for END and +642…672 for HALT release relative to the
halfline-192 edge. The RSP first offer is at `0x52c`, the 40-slot
worker completes at BREAK `0x8f4`, and both reduced arms read the
same 20 donor addresses in order. There are zero BUSY overruns in
either boot. Every observer reaches its endpoint. The inherited
LCP1 overlay has identical bytes before and after this addition.

Quiet TMEM with clean CPU refills and full-rate SP reads settles
at 9,908–10,290 ticks. The original 2,048-byte LCP1 anchor is
9,902–10,284. After removing the masked controls and subtracting
the two individual pressure effects, the remaining interaction is
+3,924…+4,360 ticks at full rate, +1,276…+1,374 alternating, and
+1,652…+1,748 when the same 20 reads run in the first half.
Dense minus alternating is +306…+404 ticks with warm CPU and
+694…+750 with clean refills. The resulting difference of
interactions is +290…+430 ticks. The forward cohort on each boot
has the same initial and settled RI words throughout both
reduced schedules and gives +290 and +430, respectively.
This is a cadence effect at fixed
descriptor number and source sequence. The experiment leaves the
specific grant sequence and dependence on scanout phase unresolved.

The independent dense-minus-alternating CURRENT and raw MI.DP
interaction brackets span zero. The clean alternate arm's
mid-TMEM observer opens at +1,701…1,746 Count from END, while the
dense arm opens at +1,580…1,608. The decoder preserves these
different apertures when comparing the partial counter. CPU loads,
the first SP marker, the SP BREAK brackets, payload and terminal
cursors, RI words, and the TMEM proof copies are retained per visit.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
the selected ares and Mupen stacks complete all 192 functional
visits on the scored cartridge, with identical payloads, guard
values and acknowledgements. Both return zero settled TMEM
and miss the full-rate interaction's lower bound by 3,450 ticks.

The first integrated cold Default reported a 16-Count #1431
lower-bound miss. It was the only inherited verdict difference.
The candidate warm ALL and both matched current-main batches
passed. The candidate and main also passed all 20 visits on
independent cold #1431 mailbox scopes. Their timing instructions,
observer image, scratch and stack placement match. One live-wrap
CURRENT bracket is earlier in the scoped candidate, with overlapping
raw MI.DP brackets. The cold batch miss remains unlocalized and the
#1431 score retains its existing bounds.

The unchanged integrated ROM at source `ac95caaf`, SHA-256
`3dc73e27f10bc0423c350a28fdab0d0063ef5155c31acf8da63903068ab92935`,
passes the repeated cold Default and warm ALL with 1,330 rows each,
255 expected skips and zero inherited verdict changes against the
fresh main comparison. The host suite ran 165 tests with nine optional
optical skips. Both gate runs and the paired #1431 diagnosis are
retained in the scope archive.

## QRV1 queued draw row visibility

[QRV1](../rdp.md#qrv1-queued-draw-row-visibility) passes 536 visits
on each of two independent direct SummerCart64 cold boots with NTSC,
an Expansion Pak and four neutral controllers. The addressed request
SHA-256 is
`dda3164dbacee80c06d7f789f93b7fe4f391411b9d0939dd7e5d035a5e524e00`.
The scoped cartridge is
`baa1e0bcb682dc2b7873ff7d2884a742f8f2de332bba7777ff7263eebb4de15f`.
Its cold raw packets are
`bbd295f684fa85e3043a953df2af8e07fff896c1f35a44b0c5b6fa796195fdc2` and
`f9f876c88b2f3120bec9c99f7edd8ab0019f464eef36cf9a7160d37116d91129`.

Both reciprocal orders and all four combinations share the measured
+580…609 Count END aperture at halfline 192. The QDR1 scratch image
is byte-identical at `0x801ea000`. The END store is at `0x801ea150`
and the one-shot LHU is at `0x801ea260`. The only timed list
difference is the slot at `0x5000a0`. The texture and mode are
primed before the offer. Each draw covers 4,608 pixels, and both
sync treatments retain the same full surface hashes for each mode.

The ordered first-to-last public paint spread is 8,889–9,092 Count
for the predecessor and 8,833–9,170 for the successor. Both middle
rows lie between their first and last rows. The matched last-to-first
intervals are +108…+334 with NoOp and +230…+377 with PipeSync.
Five of six usable paired first-successor contrasts are positive
with PipeSync, ranging from +13 through +185 Count. The remaining
pair spans zero, and two pairs are inverted and retained as raw data.
All six usable last-predecessor contrasts span zero. The signed
increase in the boundary interval resolves above zero in two of
six pairs. These windows separate row progression from the
successor onset delay. The exact drain and grant sequence remains
unresolved.

Terminal CURRENT is +104…188 Count across all hardware visits.
Raw MI.DP is +18,462…18,676. Three of eight matched PipeSync IRQ
contrasts are strictly positive. The other five include zero. Six
individual marker windows on the second boot invert when ordered by
Count. The decoder retains the contributing raw reads and omits an
inverted bound from the signed differences.

The selected native stacks under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
preserve all 536 functional visits, command hashes, full output hashes
and marker values on each stack. The selected ares packet frontend
reaches its field limit. The verified extended frontend runs the
same pinned device objects. It still reads clear at the first
successor marker at +9,860 Count. Mupen already reads paint by
+8,966 in every profile. Their raw MI.DP bounds are respectively
+17,340…17,492 and +17,465…17,538 Count, and both miss the timing grade.

The integrated ROM from `346dbd9e`,
SHA-256 `90e31f828668430946149ce8e0c2f58a77bf0286f0fb91f5eb1b1231e0124335`,
passes 1,331 rows each in cold Default and same-boot warm ALL, with
256 expected skips and zero inherited verdict changes. The host suite
ran 165 tests with nine optional optical skips. The shared fixture
commit builds with identical loaded bytes to main apart from the
displayed revision.

## DSW3 varying thin depth rows

[DSW3](../rdp.md#dsw3-varying-thin-depth-rows) passes all 80 visits
on each of two independent direct SummerCart64 NTSC Expansion Pak
boots. The addressed request SHA-256 is
`39c1d0b39b5f549de64900d11ab11eb479353d92f9d0bd679871cf51e99d87d0`.
The scope cartridge SHA-256 is
`ee21da71305fbee4a51b64402385764f3a796e555ba7777ff7263eebb4de15f`.
The two raw packets are
`3da5abd942b53742c08bd2a349c221cf78e182ffad2489ca33abef061bfc0ad7` and
`7fb350901d23e25b67ca3e994fe14e3f9941b764c510afff4a8a89f575ebfcdd`.

The DSW2 sampler is byte-identical at `0x801ea000`. Both boots
and reciprocal orders share the +580…611 Count END aperture from
the halfline-192 transition. All 16-draw arms end at `0x500b08`.
Each far-clear row publishes color and Z. The near-clear visits
retain empty write masks. The packet preserves both 16.16 edges,
per-row coverage, guard words, the separate terminal CURRENT and
raw MI.DP observations, and the pre-launch and settled RI words.

For the aligned 8-to-1 taper, walking raises touched qwords per
footprint from 19 to 25 at 12 rows and from 38 to 50 at 24 rows.
The far walk-minus-stationary raw MI.DP contrast at 12 rows spans
−9…+295 Count. At 24 rows it is +3,831…+4,041 Count passing
and +2,873…+3,176 Count rejected. The 24-row 16-to-1 control moves
from 63 to 73 observed qwords, with +11,223…+11,433 Count passing
and +8,631…+8,841 rejected. The half-pixel shift at 24 rows adds
+183…+392 Count in the far 8-to-1 cases. The corresponding near
envelopes include zero. The geometric word totals leave a substantial
height and width dependence in the signed timings.

The mixed trains retain the same 12- and 24-row footprints and
settled surface hashes in both orders. Interleaving near-rejected
draws delays terminal CURRENT by +563…+877 Count and advances raw
MI.DP by 87–297 Count. The far comparison delays terminal CURRENT
by +1,042…+1,264 Count, with a raw MI.DP envelope spanning zero.
The mid-list cuts cover different prefixes of the two schedules.
The terminal comparisons retain equal full coverage.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both native replays preserve all 80 command and surface witnesses.
Selected ares gives +1,044…+1,260 Count for the 24-row 8-to-1
passing walk and +849…+1,071 for the 16-to-1 passing walk. Selected
Mupen spans zero in both. The sealed ares frontend reaches its
packet budget. The verified extended frontend uses the same pinned
device objects. The fixture grades the functional and phase
witnesses. Signed timing remains diagnostic.

The integrated ROM from `63ccde30`,
SHA-256 `e34db20ec681aae09f5324def4840278e3c3809939b4af72f97fe7b71c3c29ed`,
passes 1,332 rows each in cold Default and same-boot warm ALL, with
257 expected skips and zero inherited verdict changes. The host suite
ran 165 tests with nine optional optical skips. The shared fixture
commit builds independently. The inherited DSW2 overlay differs only
in the assertion's source-line immediate.

## LCP3 LoadBlock CPU refill spacing

[LCP3](../rdp.md#lcp3-loadblock-cpu-refill-spacing) passes all 240
visits in two independent direct SummerCart64 NTSC Expansion Pak cold
boots. The addressed handoff SHA-256 is
`7dbb24b75afab03b3d58dfc0b3e21e69fde1462eaea4ccfa0e2c2563664c9649`.
The scope ROM SHA-256 is
`cd77113f54aca8ed2579cb64f148746d8f529a88250940a8e4d701d074b11dc6`.
Cold packets are
`6958c57021fe378844b0022b4c10388179c813ee0891645abdeb92a82ceb2898` and
`ba2549edee469c4ab59abe408a7266c27fa3b5f7cf0aeb18d4b2ecf57b87d9fe`.

The mapped command address is `0x227800`, the source is `0x57d1c8`
and the dependent LW group starts at `0x801ea16c`. The RSP worker
matches LCP2 at offer PC `0x52c` and BREAK `0x8f4`. Both boots
share +578…608 Count for END and +642…672 Count for HALT release
relative to halfline 192. All full-SP arms complete 40 descriptors
and both boots have zero BUSY overruns. The packet keeps the RI
reads before and after the timed window.

| CPU profile | Cold LW with full SP and quiet upload | Quiet TMEM interaction |
| --- | ---: | ---: |
| Full | 576–584 | +3,904…+4,040 |
| Half, even | 284 | +1,162…+1,320 |
| Quarter, even | 142 | +502…+660 |
| Half, clustered | 284 | +1,156…+1,406 |

Using a single constant cost per cold access across the entire
recorded CPU window overpredicts the lower-rate interaction.
The equal-miss cluster-minus-even contrast spans −6…+96 ticks.
The measurements leave the precise grant phase unresolved. The
half-rate raw MI.DP interaction is positive in all four cohorts
for either half-rate pattern. The quarter-rate raw MI.DP and all
reduced-rate terminal CURRENT interaction intervals span zero.
The unpaced pair retains the original LCP2 sampler and shows why
the extra Count gate matters. Its quarter-pattern visits still
perform 492 cold loads with SP active, close to the full-rate arm.

On lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
the selected ares and Mupen complete every visit with matching
command, texture, SP payload, surface and ACK witnesses. Both
return zero settled DPC_TMEM and miss the retained warm/local
upload band's 3,300-tick lower bound. The guest preserves that
timing control. The new spacing contrasts are diagnostic.

The integrated ROM from `228193f9`,
SHA-256 `74ad0503c3410d6ba6092575d59cb42d2e86cf976276f34bf6e4df64022c2384`,
passes 1,333 rows each in cold Default and same-boot warm ALL with
258 expected skips and zero inherited verdict changes. The host
suite ran 166 tests with nine optional optical skips. The loaded
timing images in the inherited LCP1 and LCP2 overlays match main.
Those overlays' other differences are GP-relative flag relocations.

## LCP4 LoadBlock SP donor placement

[LCP4](../rdp.md#lcp4-loadblock-sp-donor-placement) passes all 384
visits on each of two independent direct SummerCart64 NTSC Expansion
Pak boots. The addressed request SHA-256 is
`5f088d1ee2b2f1e8264eb3ac02450eeafca3f00a9f6df607416ccead1c9084f7`.
The scoped ROM SHA-256 is
`04e6281622fbdd607d121b51c5666ff61828e61468e7dc71a9e63143d4cd024e`.
The raw packet hashes are
`e688e3effdffa1b92c5254bf1d9087f8e99030264d24e7ea4ce1d88bb0168bac`
and `b628f8c99e0a88cc432f88976347edc18f9e120027a868d63b2202520eb94fc3`.

The full-window CPU and RSP images match LCP3 byte for byte. The
first dependent CPU LW is at `0x801ea16c` and the first SP RD_LEN
offer is at `0x52c`. The mapped texture source stays at `0x57d1c8`.
Each active SP arm issues 40 reads of 320 bytes at a 512-byte stride.
Both boots observe zero SP overruns across all arms. Every reciprocal
cohort has an intersecting halfline-192 END and HALT release aperture.
The early and late CPU cuts cover +3,007…3,218 and +8,207…8,438
Count from release, respectively. They fall on opposite sides of the
independent raw SP interrupt in all 96 matched cohorts over the two boots.

| SP donor | Quiet joint TMEM penalty | Change from original placement | Masked CPU refill change | Uploading CPU refill change |
| --- | ---: | ---: | ---: | ---: |
| `0x460000` | +3,838…+3,970 | — | −40 | −48 |
| `0x240000` | +2,568…+2,886 | −1,402…−958 | −40 | −56…−48 |
| `0x560000` | +2,458…+2,532 | −1,474…−1,306 | −32 | −48 |

The TMEM term subtracts the isolated CPU and SP effects after pairing
uploads with their masks. The last two columns compare active SP with
local SP in the same quiet full-rate CPU arm. Changing the donor region
reduces the joint texture penalty while preserving a substantial CPU
refill deficit with masked commands. This identifies a placement
dependence in the measured interaction and leaves individual bank
mapping and grant priority open.

The reverse original-versus-texture quiet cohorts also match the
pre-launch RI word across all relevant visits on each boot. The signed
TMEM contrast in those cohorts is −1,474 and −1,306 ticks.
The independent terminal CURRENT and raw MI.DP placement intervals
span zero in every cohort. Those intervals include masked witnesses
that were already positive at the first poll.

On reference lock
`a6c6bf721e37e3015c22c6c42b88d17190628a3d52f5a7c4e51337708263bf1a`,
selected ares and Mupen complete all 384 functional visits each.
Both report zero TMEM interaction at every donor. The full-rate
quiet upload SP contrast is −8 CPU refills in ares and zero in Mupen
at all three placements.

Integrated ROM `51f375529ab4fe38bfb465dd4257a8aaca43522fd63330d9f8751c502240a774`
at `1199c8a6` passes cold Default and same-boot warm ALL, each with
1,393 rows, 256 expected skips and zero unexpected outcomes. The
original 240-visit #1549 holdout passes after the reordered run. The
eight-visit Default case takes 167.3 ms in the guest and
174.6 ms end to end in the reordered run after #1546. This covers
overlay load, setup, scoring, and guarded SP, DP, and VI cleanup. The
explicit 384-visit scope takes about 6.45 seconds in the guest. The
host suite ran 170 tests with nine optional skips.

## LCP5 LoadBlock SP length steps

[LCP5](../rdp.md#lcp5-loadblock-sp-length-steps) passes all 144
visits on each of two independent direct SummerCart64 NTSC Expansion
Pak boots. The addressed request SHA-256 is
`ed7f63022894b4fef3f1920e1cbfcbc1265c74502ee17722d8b19d68468d2874`.
The scoped ROM SHA-256 is
`008146b651b08d040c985029c0d793ae368a7806ade628a2edecff608c9571a9`.
The raw packet hashes are
`ac6e6c487b0b049d11868854b9fbc175d566a9feffa5a0de250ea6963899fc63`
and `75bba0afaaf845d13b1937ae62f3a2e2171d3c5ab6ac078b0e0b527201cfb795`.

The quiet sampler and resident RSP images match LCP3 and LCP4.
The END and release apertures across both boots intersect at
+578…608 and +642…672 Count from halfline 192, respectively.
RI_LATENCY reads `0x0f` before and after each complete sweep. Both boots
observe zero SP BUSY overruns. Every early CPU visit closes
+3,006…3,219 Count from release and has SIG0 set with HALT, BROKE
and raw MI.SP clear in the post-return snapshot.

| SP bytes per descriptor | SP-only TMEM step | Joint TMEM step | Full-window masked CPU refill step |
| --- | ---: | ---: | ---: |
| 120→128 | +2…+60 | −128…+28 | 0 |
| 128→136 | +332…+364 | +1,234…+1,572 | −8 |
| 136→144 | −62…+8 | −198…+328 | 0 |
| 248→256 | +6…+116 | +168…+272 | 0 |
| 256→264 | +268…+388 | +1,234…+1,424 | −8 |

The TMEM steps are within-visit differences after subtracting masks.
The joint step subtracts the warm-CPU SP step from the refilling-CPU
SP step. At both boundaries the early masked visits preserve the
same completed CPU refill count, with one fewer eight-load block by
the full quiet close. The increments above 128 and 256 bytes are
larger than their adjacent controls. They delimit a continuation
effect in the workload and leave individual request-grant timing open.

On reference lock
`a6c6bf721e37e3015c22c6c42b88d17190628a3d52f5a7c4e51337708263bf1a`,
selected ares and Mupen complete all 144 functional visits each.
Both report zero TMEM steps and read RI_LATENCY as zero at the
unchanged endpoints. The console's warm baseline and continuation
timing bands remain active in the guest.

Integrated ROM `53d43fbd88b535fe75af3c43c450849aeb6e319ece1bfbed3a1640ec6f5b81bd`
at `ab34233e` passes cold Default and warm ALL with 1,394 rows
and 256 expected skips in each. The original 240-visit LCP3 and
384-visit LCP4 controls pass in the same boot. The eight-visit
Default case takes 160.3 ms in the guest and 167.6 ms end to end
after #1546, including the overlay load, setup, scoring and SP, DP,
and VI cleanup. The explicit scope takes about 2.43 seconds in the
guest. The host suite ran 170 tests with nine optional optical skips.

## DSW4 depth interior edge

[DSW4](../rdp.md#dsw4-depth-interior-edge) passes all 96 visits
on each of two independent direct SummerCart64 NTSC Expansion Pak
boots. The addressed request SHA-256 is
`448fc353af74037ebc0a106909030276c37ed9d34889b3352806e52a4de4a0bb`.
The scope cartridge SHA-256 is
`ebc349ff5c24ed0b9687c177ab8547d9a76b01a0e29880c524aedce5d0f95b27`.
The two raw packet hashes are
`04488258c4af3064f67084d97856dea25518cdb3fdcb24689bb7f6e0ddb9ef98`
and `fdbc753151841223113423c03bbe04dc00532b118532db67402e2f997cf442f2`.

The 16-draw list at `0x500000` ends at `0x500b08`. The sampler
matches DSW3 at `0x801ea000`. Both cold boots and both reciprocal
passes share +580…611 Count from the halfline-192 edge to END.
All passing geometries retain their row masks and final depth.
All near-clear visits preserve empty write masks. Early cuts,
mid-list CURRENT after eight draws, terminal CURRENT and the
independent raw MI.DP brackets are retained.

| Passing row-12 peak | Winding | Touched qwords per plane, vertical → walk | Raw MI.DP walk minus vertical |
| --- | --- | --- | --- |
| 8 pixels | Original | 37 → 52 | +568…+875 Count |
| 8 pixels | Mirrored | 36 → 51 | −14,025…−13,434 Count |
| 16 pixels | Original | 63 → 75 | +3,832…+4,041 Count |
| 16 pixels | Mirrored | 60 → 73 | −10,566…−10,263 Count |

All four mirrored 8-pixel IRQ pairs match the pre-launch RI word.
The 8-pixel mirrored walk advances mid-list CURRENT by
4,880–5,295 Count and terminal CURRENT by 11,987–12,399 Count.
The mirrored vertical arms add about 15,000 Count to raw MI.DP
relative to the original vertical arms at both widths. Their
walking counterparts differ by at most 872 Count. Direction and
surface-word placement vary together in the reflected geometry.

Moving the 8-pixel peak up to row 4 retains the nominal area and
the vertical arms' observed total and peak qwords. Both vertical
raw MI.DP envelopes span zero. The walking arms advance raw MI.DP
by 90–394 Count and 281–583 Count in original and mirrored
winding, respectively, while retaining a three-qword peak.

The selected ares and Mupen preserve all 96 functional witnesses
under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
With the previously verified extended capture frontend and the
selected device objects, ares gives +1,139…+1,358 Count and
−685…−467 Count for the original and mirrored 8-pixel walk
contrasts. Mupen spans zero for both. Signed timing stays
diagnostic.

The integrated ROM from `232b8e2b`, SHA-256
`e36b829943240dd28017c7845775f983238f3196020355e265f84bc3403da150`,
passes 1,334 rows each in cold Default and same-boot warm ALL,
with 259 expected skips and zero inherited verdict changes. The
host suite ran 166 tests with nine optional optical skips. The
DSW3 overlay is byte-identical to the baseline.

## QRV2 color row granularity

[QRV2](../rdp.md#qrv2-color-row-granularity) passes all 624 visits
on each of two independent direct SummerCart64 NTSC Expansion Pak
boots. The addressed request SHA-256 is
`61d080f2c41e7d9a6a4eb90c16c1782ffee2880d128f60d0755eda043e75779a`.
The scope ROM SHA-256 is
`ef20c624cf1f44b8716df0519991d335752ad2efcd0a7d7e85b3e1bc731b5efc`.
The two raw packet hashes are
`00def58c29af937117a10f1197950391a56a6678f50c2ceb6ea327b1f699b52a` and
`ab0d04b8a786f563b235af736ff909a594e54d5d8ae722d9a5ee6bc614cc5072`.

The sampler matches QRV1 byte for byte at `0x801ea000`. The two
reciprocals on both boots share +580…609 Count from halfline 192
to END. All settled witnesses agree with QRV1's NoOp force-blend
control. Terminal CURRENT is +104…188 Count and raw MI.DP is
+18,462…18,607 on independent visits.

With common programmed ages, matching pre-launch RI and actual
overlapping LHU brackets, the left marker sees paint and the
right marker sees clear in 51 pairs at row 0, 29 at row 24 and
23 at row 47. The usable same-RI right-minus-left envelopes are
+83…+209, +58…+201 and +93…+153 Count, respectively. The probe
measures CPU-observed visibility with a single uncached LHU per
visit.

No matched-RI cohort has a resolved middle lead relative to the
line between the left and right observations. One pooled row-47
pass gives −103…−28 Count. The two usable matched-RI row-47
bounds are −35…+6 and +21…+32 Count. Open and inverted windows
are preserved. The left-column row-24 observation is
82–192 Count earlier than the interpolation between rows 0 and
47 in all four matched-RI cohorts, with left-only rows 12 and 36
retained in the same packet.

The selected ares and Mupen stacks under lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`
pass all 624 functional visits. Neither produces a matched
mixed left/right observation. Raw MI.DP is +17,340…17,423
Count on ares and +17,465…17,538 on Mupen. Ares uses the
verified extended capture frontend with the selected device
objects. The guest retains the inherited QRV1 timing grade for
left anchors and device events. Horizontal comparisons remain
diagnostic.

The integrated ROM from `c50e1af0`, SHA-256
`1a500c94d49093a38fc2ae6864e40ca21d4ab764b79c1d1da571d4b9e4ffb8f8`,
passes 1,335 rows each in cold Default and same-boot warm ALL
with 260 expected skips and zero inherited verdict changes.
The host suite ran 166 tests with nine optional optical skips.
The inherited QRV1 overlay has two pointer relocations outside
its unchanged sampler.

## QRV3 color visibility through SP DMA

[QRV3](../rdp.md#qrv3-color-visibility-through-an-sp-dma-read)
passed 528 visits on each of two independent direct SC64 cold boots,
with both traversal orders in each boot. The three-visit #2838 Default
row passed in 148.2 ms cold and 144.4 ms warm, measured from USB
dispatch to test end. The intervening #1551 replay passed all 624
visits and matched the command, color and depth hashes in both the
original QRV2 and the QRV3 packets.

At the +4,688 programmed gate, the eight matched SP observations
capture the painted left and clear right qwords in separate visits.
Their pre-offer marker arrivals span +4,651…4,659 Count from END,
the post-offer markers +4,656…4,664, and the post-drain markers
+4,676…4,689. The parked CPU's separate LHU bracket is
+4,692…4,711. The completed DMA samples the same left/right states
by an earlier upper bound at this gate. At the crossing, wider
per-visit sample intervals leave the signed SP-versus-CPU
publication difference unresolved.

Over the full grids there are 33 mixed SP pairs with intersecting
apertures, all left painted and right clear. Of the 528 target qwords
retrieved across the SP marker visitors, 317 are entirely clear and
211 entirely painted. Each halfword remains in the raw packet.
The 174 matched peer-DMA and 174 target-DMA comparisons with parked
SP all have raw MI.DP difference brackets that include zero.
The sham gives one resolved early bracket of −216…−62 Count at the
early reference, with the other 175 sham brackets overlapping zero.
The decoder preserves the by-gate and reciprocal results.

The scope ROM SHA-256 is
`4821fc9b857f970625311f4f089e632e32ce23841043fc6c38c83a579f04a2cd`.
The archive under that hash retains the raw packets, timing and surface
guards, and addressed request SHA-256
`a98d586b0ac38f5d413719e109de993d23e40e2d60a82a4627c400159a567c68`.

## VPR1 mixed cache pressure across vertical blank

[VPR1](../rdp.md#vpr1-mixed-cache-pressure-across-vertical-blank)
passes all 12 visits on each of two independent NTSC direct
SummerCart64 cold boots with an Expansion Pak. It uses four
resident-texture no-Z draws and one measured mapped END. The
addressed request SHA-256 is
`a900a80f515c342e2b8e75244b794098b363b3f767fae94b7a2bf3e465c0e535`.
The scope ROM SHA-256 is
`c94ef53796849bf3210e3b770910d85b4be5293fe08ca7f789164dc71fee1357`.
The raw hardware packets are
`f9ba4312632348912c3ea61855eaeebfab2fda2da9a7d3c72b76489d6027f213`
and `49c4e698eefa53b9e96188fdf138b5d9944b502c07d5f98c9deb273f5b80afc7`.

All visits complete 512 calls, 1,536 loads and 512 stores,
with no openings a full 192-Count period late. The mixed
arms alternate tags at each demand index. In the dirty
arm the first D conflict in each group evicts a dirty
victim, as checked by the backing ordinals and final tags.
The last burst access closes by +118,751 Count. Raw MI.DP
arrives after the workload in every visit. Terminal
CURRENT can advance to END while the last draw's work is
still outstanding.

At the late launch, the last pre-blank and first post-blank
cuts read halflines 506 and 516. Both show terminal CURRENT
with PIPE_BUSY set and raw MI.DP clear. The fixed V_START
ends at 511. These cuts bound the programmed VI transition
while the RDP remains busy after intake of the fourth draw.

The table shows hulls of signed Count intervals paired within
a cold boot and reciprocal order. The four relative launch
apertures intersect for every mixed-pressure interaction.

| Matched contrast | Terminal CURRENT | Raw MI.DP |
| --- | ---: | ---: |
| Late minus early, resident | −783…+1,549 | −7,943…−6,907 |
| Late minus early, mixed clean | −783…+783 | −10,502…−9,464 |
| Late minus early, mixed dirty | −794…+791 | −10,760…−9,721 |
| Change in mixed clean minus resident | −2,332…+1,566 | −3,341…−1,521 |
| Change in mixed dirty minus resident | −2,343…+1,574 | −3,344…−2,035 |
| Change in mixed dirty minus mixed clean | −1,576…+1,572 | −1,296…+527 |

The same clean and dirty bursts add substantial absolute delay
to terminal CURRENT in both phases. The phase interactions for
that endpoint include zero. The raw interrupt shows a smaller
mixed-pressure penalty at the late launch. The measured change
in the additional dirty cost includes zero.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both reference stacks pass all 12 functional visits and preserve
the hardware color hash `0x0b1d7bc5`. Ares uses the verified
extended packet frontend. The resident raw MI.DP late-minus-early
bands are −270…+270 in ares and −259…+259 in Mupen. Both
engines' clean and dirty pressure interactions include zero.
The original CRP1 timed image and demand stub remain byte-identical.

The integrated ROM from `87b337ee`, SHA-256
`1b701ae01f6a418109fe042604f6fc13aec1face4770460182e523d843b37faf`,
passes 1,339 rows in cold Default and same-boot warm ALL,
with 264 expected skips and zero inherited verdict changes.
The host suite ran 166 tests with nine optional optical skips.

### Compact mixed-dirty interrupt timing

The compact #1575 path uses two independent beam gates for the early
and late mixed-dirty arms. Gate alignment does not synchronize their
RDRAM refresh phases. The CI8 COPY cold Default run retained a signed
MI.DP bracket of −11,526 to −11,001 Count, 231 Count beyond the lower
bound inherited from the full scope. The LRS1 qualification had already
reported the same −231 Count miss with its byte-identical VPR1 overlay.
Both the CI8 packet and the closest historical passing packet completed
512 groups in each arm and preserved the launch aperture, render
witnesses and DP acknowledgement. Their late mixed-dirty interrupt
appears one 256-Count poll apart.

The compact lower bound is −12,050 Count. It combines the earliest
late-dirty and latest early-dirty endpoints independently, allows one
additional 256-Count poll for each arm and rounds outward. The in-ROM
comparison still checks the upper bound, the resident contrast and the
mixed-dirty interaction. The full #1555 grade and the timed sampler
are unchanged. The raw packet retains both endpoints of every comparison.

### Joint overlap audit

The original resident band −7,950…−6,900 was rounded from the
console hull −7,943…−6,907. That hull already includes the console's
END and MI sampling uncertainty. Intersecting a new observed interval
with it admits uncertainty on both sides. With a 527-Count new interval,
for example, an observation of −8,477…−7,950 passes at its upper endpoint.
The old compact value −7,950 alone cannot distinguish that result from
an exact −7,950. The two passing ares Default receipts retain the scalar
and no raw #1575 interval. The saved failing ares Default packet retains
−8,966…−8,439 and therefore misses by 489 Count under the original rule.

The qualified VPR1 rule caps each launch-relative MI.DP bracket at
288 Count. It retains the 256-Count polling cadence and existing
reference bands. The new constraint intersects each measured
late-minus-early interval with its reference, then projects each
pressure-minus-resident interaction back onto that same resident
interval. The visit passes only if one resident delta satisfies both
constraints in #1555, or the dirty constraint alone in #1575. The
original independent check values are still shown in compact results.
A joint-only failure reports the gap between the required resident
endpoints. Scoped RAW diagnostics show the actual endpoints and
feasible interval even when a valid measurement misses a timing band.

The finer-poll scout preserved the fixed workload and the programmed
post-burst cuts, then polled MI.DP alone every 64 Count after terminal
CURRENT. Its 71…74 Count arm brackets resolved a valid reverse mixed-clean
contrast of −9,414…−9,271, 36 Count beyond the established upper bound.
The early mixed-clean IRQ in that visit was +187,971…188,042, earlier
than the coarse-poll hardware controls. The retained poller avoids
basing the grade on this changed observation path. The scout packet
and the matched coarse-poll controls remain in the evidence archive.

The final #1555 passes 12 visits on each of two independent direct
SummerCart64 cold boots. Final #1575 passes four visits on each of two
additional cold boots. All visits share a relative END launch aperture
of +580…611 Count from the sampled 192 or 436 VI edge. Both observed
RI BANK values occur before and after runs. These snapshots leave the
precise refresh phase at the offer unresolved. The settled command,
cache-tag, dirty-backing, color/depth and interrupt-ACK guards pass.
Per-arm MI.DP age brackets span 260…266 Count. Every final console
visit has a shared feasible resident interval. The host tests run
432 cases with 42 optional skips, including exact endpoint contact,
disjoint and oversized brackets, and mutually inconsistent overlaps.

The pinned ares `46423a92` reruns the final #1575 and #1555 ROMs
with all functional guards intact. The resident signed brackets are
−8,968…−8,441 and −8,967…−8,442, respectively. They remain disjoint
from the resident reference. The old Default and new scoped records
preserve the same failing comparison to within three Count at the
nearest endpoint.

| Scope | ROM SHA-256 | Boot A raw SHA-256 | Boot B raw SHA-256 |
| --- | --- | --- | --- |
| #1555 | `af5f3e7c0e7eb17245139a43d6bf12a7eaa7366428e1b8ccc6be9a96b31bffd8` | `1c36cc6fa014ddd0271009c9654471d664f5654d18940e0ec1c61912d7c40f3d` | `1aeeeaaab47b971f1c65cc8a539b1fab062b6114b2b94fbc557b91c9fac89c75` |
| #1575 | `ac7d4e82dd59f4cfa2ce3558799a88983ce91b410f9324b1d9e32577289f50c1` | `7892940bcb1db9062055c7be04724bac7f4d2145b5730c07e59f521ffc884bb9` | `2ae4330d2399675d8f1183a8f9cfed67741ce23830e1aaa2f60066532cc6713b` |

The addressed request SHA-256 is
`861c894f5c02905576ae29f8b54ada984b086d61bae377491cc9a30672de46fe`.
The checksummed packets, ROMs, and interval analysis are under
`Accu64Validation/runs/vpr1-overlap-audit-861c894f5c02-scoped/`.

#### RSA1 coverage exposed by warm ALL

The first full-suite replay passed VPR1 in both generations. Warm
ALL failed #2497 with `BAD_COVERAGE` (`0x100`). In the retained RSA1
packet, both remote-prime +14-clock visits fit +35.178…+52.187
clocks. Their upper endpoint extends just beyond the established
+12…+52 held interval. The next scheduled cut at +28 fits
+44.660…+66.918. All functional and applicable timing checks pass.
The earlier RSA1 warm receipt in
`Accu64Validation/runs/refresh-bank-strobe-admission-30a1807fef4c/optimized-warm/`
has fully contained falling and rising BANK witnesses at +28.

The repair adds compact cuts at −4, +2, +8 and +20 clocks around the
existing +14 cut. Projecting the failed +14 visits six clocks earlier
at the same residue gives +29.178…+46.187, inside the established
interval. The ROM preserves the previous cuts, sampler and timing
bounds. Both repaired compact boots pass all 410 visits, and the
unchanged full RSA1 forward holdout passes 1,546 visits. VPR1 passes
both scoped paths on the repaired build. The pinned ares VPR1 scope
packets are byte-identical before and after the RSA1 schedule repair.

## VRV1 same-page refill and dirty victim under scanout

[VRV1](../rdp.md#vrv1-same-page-refill-and-dirty-victim-under-scanout)
passes all 816 visits on two direct SummerCart64 cold boots
of ROM `1380f30240f279b88356ee60580a4a52af38a515575078423ad0820fdfcd2660`.
The raw packet SHA-256 values are
`3fedad9d247901bb1843d8f1e1ca061bcbd992c4c6318442ce8643b9559f0620`
and `ba4c657a9528e236c7e7cda8bc8da15b202f8b709b006c48403fbc100127456a`.
The measured load PCs are `801ea200`, `801ea258` and
`801ea268`. The HRP1/HRE1/HVR1, DCT1 and RSO1 installed images are
byte-identical to the baseline. The qualified profiles and both
scout ROMs use the same VRV1 installed image and PC table.

Each boot retains 794 visible-minus-empty comparisons with
intersecting fitted first openings and prime returns. Of those,
397 on boot A and 396 on boot B share both RI endpoint values.
There are three contiguous field segments on each boot. Every
sample keeps both raw VI_CURRENT read brackets and absolute Count.
The field fit keeps the phase of each visit within the sampled
brackets. The programmed gates below identify groups, and the
packet retains each visit's observed opening.

The ranges show visible minus empty in Count with common RI endpoints.
The tail begins at the first-use close and ends at the third-use close.

| Gate | First victim | Extra NOPs | First return | Second demand | Third demand | Tail |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 1208 | Clean | 0 | −1…+1 | 0…+1 | 0…+1 | 0…+1 |
| 1208 | Dirty | 0 | −1…+1 | 0…+1 | +13…+16 | +13…+16 |
| 1232 | Clean | 0 | −1…0 | −1…+1 | +13…+14 | +12…+14 |
| 1232 | Dirty | 0 | −1…+1 | +20…+23 | −1…+1 | +21…+24 |
| 1248 | Clean | 0 | −1…+1 | +11…+19 | −1…+1 | +12…+19 |
| 1248 | Clean | 16 | −1…+1 | +3…+5 | −1…0 | +3…+4 |
| 1248 | Dirty | 16 | −1…+1 | +11…+18 | −1…+1 | +11…+19 |
| 1264 | Clean | 0 | +12…+17 | −1…+1 | −1…+1 | 0…+1 |
| 1264 | Dirty | 0 | +12…+21 | −1…+1 | −1…+1 | 0…+1 |

The first return takes 18–19 Count with either victim in empty V.
Dirtying the victim moves the following adjacent demand from
18–19 to 33–34 Count. The 16-NOP gap reduces that demand to
25–26 Count. The full train still pays for the victim. Each
resident load takes 2 Count throughout the sweep.

The scanout delay can appear after an unaffected first return or in that
return itself. At +1232 the dirty treatment moves most of the visible
delay from the third demand to the second. At +1248 the gap absorbs part
of the clean tail effect while the dirty arm still sees an excess on the
second demand. The measurements resolve which interval pays. Individual
VI and CPU grant ownership within an interval remains unobserved.

Under reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
both emulators complete all 816 visits with the tags and data intact.
Ares uses the verified extended packet frontend and times the
empty clean first return at 25 Count. Mupen takes 25–26 Count and
flags 145 prime-to-opening intervals after its one-Count KSEG1
prime. Both assign about +14 Count to the visible dirty second
demand at every sampled gate. Their clean first returns lack
the physical scanout step.

Compact Default #1583 passes its eight cold visits on ROM
`a3d34992293db032bc15aec13c3090bb1a97281e49da3d4c079b8218e5945fce`.
Its packet SHA-256 is
`c70e45e236646f98816b353a6eee1bb5ccf802e33724c9a3f8e8d29b7f04e199`.
At +1232 the clean and dirty first-return contrasts are 0 and
+1 Count, with tail contrasts of +13 and +21. At +1264 the two
first-return contrasts are +15 and +14, and both tail
contrasts are +1. The cold guest interval is 181.27 ms.

Cold Default, warm ALL and `SHUFFLE 1` each pass #1583 and
complete 1,361 rows with 250 expected skips. Targeted
`RUN 1583` takes 194.17 ms including overlay load and cleanup.
The guest reports 181.23 ms for setup and the measurement.
The host suite runs 170 checks with nine optional skips.

The cold candidate measured −257 Count in #822. Exact main
`11c0fa1b` measured −250 in the same lease and the preceding
LRS1 qualification measured −254. The candidate's +43 and +45
Count #1556 results match the prior target-refill timing outlier.
Its installed worker is byte-identical to exact main. The
candidate's reordered batch reports zero issues.

The addressed handoff SHA-256 is
`93d1c9c3441c540cbc1f18010bf0f9aec0a67cf212dd8b966121c977a53da6e9`.

### VRV1 successor return qualification

An original-console sweep with the successor checks and the old
VI_CURRENT midpoint moved the clean +1232 excess to the second
demand in row 312 (+24 Count). Row 313 put it on the third (+12 Count).
The visible rows had overlapping opening and prime apertures under the
old reference, leaving both placements possible at the programmed gate.

The revised fixture uses the fresh line-192 VI compare seen in CP0 Cause
and phase 2 relative to the guarded DPC origin at the first load. The
Cause brackets span 3–4 Count across the qualified cold and warm samples.
In both visit orders, the full sweep exercises both observed RI BANK
values. All 816 cold sweep visits, eight cold compact visits, and both
warm compact dispatches pass. The intervening #1585 and #4001 dispatches
also pass. The cold compact fixture takes 181.33 ms in the guest.

| Gate | First victim | First return | Second demand | Third demand | Tail |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1232 | Clean | 0 | 0 | +13 | +13 |
| 1232 | Dirty | 0 | +21…+22 | −1…0 | +21…+23 |
| 1264 | Clean | +18…+20 | −1…0 | −1…0 | −1…0 |
| 1264 | Dirty | +18…+20 | −1…0 | −1…0 | −1…0 |

The Mupen `m80` trial with `N64_TRIAL_REFILL_HANDOFF=1` reproduces the
archived wrong successor placement with the historical compact ROM.
With both revised ROMs it matches the dirty placement and still charges
+21 Count on the clean third demand, outside the ROM's +10…+17 band.
The first and combined-tail bands are preserved.

Cold compact ROM SHA-256
`66f474bbd246c210325b2aa9ee6726e45c693948f504984ae9a102d16dbcfb83`.
Cold full ROM SHA-256
`0d76e4661a27ada7ffc34458f32277f8bcc82e55eae68db97f12d9c773e9cae9`.
The addressed handoff SHA-256 is
`6e60a600e9503d57517efe4e9d9ab932434585e44324dfe7fbc02cac5f9975b8`.

## MWF1 mixed CPU walk with frozen and live graphics service

The [MWF1 scope](../rdp.md#mwf1-mixed-cpu-walk-with-drained-frozen-and-live-graphics)
passes all 112 visits on each of two independent direct SummerCart64
cold boots with an Expansion Pak. The ROM SHA-256 is
`de1748f42f9d0b23b4334c9d679831a53f4365af68e6b651872b3b38d26bbc41`.
The raw packet SHA-256 values are
`d9e243cf6a794ff0e073ae926033fd27451bcd018ef79f8436ce9af682e80f32`
and `d4210cb170f909997f5e74eed5696ee76f27f254c8d8c4e42574c563423191cb`.
The cached load PC is `0x801ea27c` and the call PC is `0x801ea2c0`.
The physical I/D lines start at `0x420000` and `0x422800`, with
same-index alternatives at `0x424000` and `0x424800`.
Every frozen visit has END at START+11,272 and CURRENT at START+240
with DPC_STATUS `0x162` at both cuts. The first covered color and
depth words remain clear at the pre-thaw observer. After thaw, all
render, payload, tag, backing and IRQ acknowledgement witnesses pass.

All eight full mixed comparisons per video condition share
intersecting CPU issue apertures. The signed ranges below are in
CP0 Count. The interaction subtracts both individual delays from
the joint delay. Resident arms take 922–923 Count across all
backgrounds.

| Mixed walk contrast | H_START closed | Visible scanout |
| --- | ---: | ---: |
| Frozen minus drained | 0…+16 | −29…+29 |
| Raster minus drained | +424…+524 | +824…+924 |
| SP minus drained | +873…+956 | +917…+1,020 |
| Joint minus drained | +1,114…+1,233 | +1,333…+1,655 |
| Joint interaction | −271…−181 | −527…−251 |
| SP with drained NOPs minus drained NOPs | +875…+956 | +896…+1,091 |

The visible joint interaction is −527…−251 in the forward order
and −415…−292 in reverse. The closed-H_START interaction is
−271…−183 forward and −244…−181 in reverse. The 62-Count shift
retains the same signs. In the visible arms, raster adds +2…+21
Count to the first dependent return and 0…+10 through its
successor. SP alone changes these intervals by −1…+20 and
0…+14 Count, respectively.

The earlier exact 1299af90 pair preserves the calibration residual.
One forward, shifted, visible SP-only walk takes 5,554 Count. Its
late interval grows after the same four traced accesses seen in
a 5,251-Count visit. That cohort has common realized apertures and
RI-before values, an SP-only delay of +1,323 Count, and a joint
interaction of −859. The final visible timing grade includes this
hardware result and preserves the distinction from zero interaction.

For the mixed visible raster arm, terminal CURRENT is
106,751…107,185 Count after END and raw MI.DP is
109,944…110,357. With concurrent SP these brackets move to
111,149…111,935 and 114,430…115,195. Under closed H_START
the corresponding terminal and MI ranges are 90,967…91,313
and 93,808…94,134 for raster, and 94,576…95,000 and
97,418…97,734 for joint. These are observed Count brackets
with sparse post-walk polling.

With reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`,
ares passes all 112 functional visits and misses the live
timing grade. Closing H_START gives +160…+161 Count for frozen
minus drained in the mixed walk. Visible raster adds +144…+145
and SP alone gives −1…+1. Mupen completes all visits with the
settled data and guard witnesses. Its DPC reaches terminal by
the last CPU cut in each live raster visit, and the mixed SP
visits reach the SP interrupt before that cut.

Compact Default #1587 passes all seven visits on cold autostart ROM
`a80f5680f2df0f38c4039bfda0b6197907331a9bca2a853a62767bd2b2174336`.
The guest interval is 167.80 ms. The mixed frozen-minus-drained
contrast is −26 Count and the joint interaction is −331 Count.
The packet SHA-256 is
`ba6bff7af580cec6c4ea0ee544e848da4e4224d41d37a04a6e0ecce0b4d2efac`.
Cold Default, warm `ALL` and `SHUFFLE 1` each return 1,365 rows
with 252 expected skips and a timing match for #1587. Targeted
`RUN 1587` measures 175.63 ms including overlay load and cleanup,
with 167.69 ms of guest setup and measurement. The host suite
runs 170 checks with nine optional skips.

The candidate's warm #1443 PI deviation is −3 Count, matching the
previous VCS1 qualification. The PI payload base is `0x69000` in
both ROMs. Shuffled #822 measures −255 Count, within the earlier
−257…−249 Count outliers on original hardware. Exact main
`76632ecc` completes the same-lease cold, warm and shuffled runs
with 1,363 rows and 251 expected skips each. It measures −236
Count in shuffled #822, 43 Count in warm #1556, and 795 Count in
shuffled #1573. The candidate passes #1556 and #1573. The installed
MCR1 overlay bytes are identical on the two ROMs.

The addressed handoff SHA-256 is
`9d4717e8218504bae61160831fd2a6b3a7a5c9128b0b68355efd75b17dfe8bfc`.

### MWF1 compact shifted opening

The BFT1 landing comparison reproduced a warm #1587 miss on the
pre-change main ROM. All seven visits and all functional guards
completed. The visible quartet measured 4,250 Count drained, 5,139
raster, 5,112 SP-only and 5,904 joint, giving −97 Count of interaction
against the previous −1,000…−125 band. The opening brackets and first
four dependency samples overlap or nearly agree with the archived
passing compact packet. Most of the difference appears after that
prefix.

The compact profile now uses the full sweep's existing +62 Count
opening. The worker, address placements, live and frozen checks and
timing bands stay the same. Two direct cold controls give −450 and
−354 Count of interaction, inside the −527…−365 range of the original
shifted full controls or within 11 Count of its endpoint. Both pass all
seven visits and all in-ROM grades. The full sweep still includes
both openings.

## SPC2 short SP packet crossover

Two independent NTSC direct SummerCart64 boots of
`e1b48a629c978d28b2a576a1c4d0eef98b6087d4e4f45b805e2f29d75d179961`
pass all 512 visits of #1596 parameter 1. Each retains 357
fully matched live/dry pairs out of 360. The three unmatched
pairs on each boot have overlapping CPU and beam apertures
with different RI endpoint words. The comparison exports
those visits alongside the matched ones.
[Setup and decoder](../rdp.md#spc2-short-sp-packet-against-one-cpu-refill)

The single CPU LW and SP release remain at `0x801ea59c` and
`0x801ea104`. The row primers finish 77–109 Count before
release. Physically the dry clean demand is 18–19 Count and
the resident load is 2 Count. The measured opening is from
the CPU Count stamp and SP release bracket. The separate
pre-offer signal reads low through slot 72 and high by slot 76
in both placements and orders. Its observer adds its own
MMIO latency.

| Slot | Realized CPU opening after release | Clean read8 minus dry, Count | Read8 clean minus reciprocal resident, BUSY polls |
| --- | --- | --- | --- |
| 88 | +45…+50 | −1…+1 | +2 |
| 92 | +47…+52 | 0…+1 | +2 |
| 94 | +48…+53 | +7…+9 | 0 |
| 96 | +49…+54 | +6…+8 | 0 |

The rows combine both reciprocal passes and placements on
both boots. The reciprocal resident comparison matches the
RI words by taking the resident arm from the opposite pass.
At slot 92 this same comparison brackets the SP completion
shift at +2…+22 Count. At slot 94 the SP brackets overlap.

Boot enumerates 2 MiB device IDs 4 and 6 with version-1 NEC
geometry. The read-only control aperture reports identical
raw DeviceId values at both locations. The physical
same-value store witness sets RI status bit `0x2000` at
`0x522840` and `0x8000` at `0x722840`. The device register
echo and the two distinct RI bank observations are retained
separately.

Across matched slots 94 through 104, 8-byte write remote
minus sibling is 0 Count in all 24 clean pairs across both
boots, with identical BUSY counts. Matched 8-byte reads over
that interval differ by −1…+1 Count by placement. The
read16-minus-read8 contrast is −1…+1 Count with identical BUSY
counts at both placements. These cuts show no resolved
device-dependent write turnaround or eight-byte-only read
advantage at this precision. The switch in the delayed
requester is resolved independently of the packet issue
time or ordering within the RDRAM channel.

The exact reference lock is
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`.
Both references complete the 512 functional visits and flag
the crossover. At slots 88 and 96 their read8 live-minus-dry
clean contrast is −1…+1 Count. Ares has a dry clean timing
of 18–19 Count and Mupen 25–26. Neither sees the physical
extra BUSY polls for an early clean load.

The integrated ROM
`a2b54fc80163217054d3e8569b76bb9df787a9e2474783a9553457ba1582d162`
matches all eight compact visits in cold Default, warm `ALL`,
`SHUFFLE 1` and the targeted run. The full batches each return
1,374 rows with 253 expected skips. The targeted test takes
144.72 ms including overlay load and cleanup, with 141.69 ms
inside the guest. The host suite runs 170 checks with nine
optional skips.

The exact same-lease main ROM uses source `7a6388e6`. Both
ROMs have identical #1443 VI epoch, issue and IRQ sampling
instructions and an aligned PI payload at `0x69200`. The
warm lower-bound deviation is −6 Count on SPC2 and −3 on
main. The SPC2 shuffle reports −5 Count for #1443 and 795
Count for #1573 against its 800-Count lower limit. The
installed #1573 sampler and target bytes are unchanged. The
[earlier MWF1 main control](#mwf1-mixed-cpu-walk-with-frozen-and-live-graphics-service)
also records 795 Count.

Alternating targeted #1443 and #1573 on each exact ROM
produces twelve packets per test. The original #1443 lower
bound is missed in three main packets and nine SPC2
packets. Every miss is in the blank aligned first block,
with the same halfline and overlapping issue and raw IRQ
brackets. The earliest measured bracket is
`[36,454, 36,497]` Count. The lower limit for that block moves
from 36,460 to 36,450 Count in the guest and host decoder.
#1573 records 867–978 Count on main and 794–1,031 on SPC2
with its common phase, cursor, cache and output guards.
Its lower limit moves from 800 to 790 Count. Replaying the
saved packets against these changes passes all measurements.
The score adjustments leave the SPC2 overlay byte-identical
at SHA-256
`798d1cdbb7f3c139ab380290670673ac77057c47993c1330769a3ca450afe6b7`.

The score-only ROM passes both adjusted gates, and exposes
a #1045 ownership observation gap in cold and warm runs.
On the same pair of exact ROMs, 31 of 32 targeted candidate
runs miss row 128 in the first 256-Count visit. Current
main captures all three rows in every run. The observed
rows and final guards in the failing runs pass. #1045 now
allows one recapture of that visit at the same bank and
offset when a cursor sample is absent. Sampled ownership
contradictions, data failures and a second missing
observation still fail. The change is confined to the RSP
overlay and leaves the SPC2 overlay byte-identical.

The final integrated test ROM
`6788cf89610d5e9383f7593527b7831032fea1880b1e0762ee4a2821d71e7a51`
passes #1045, #1443, #1573 and #1596 in all three suite
orders. Cold Default and `SHUFFLE 1` report zero issues.
Warm `ALL` reports the inherited #817 timing excursion of
+70 Count against +64. An [earlier exact-main focused run](cpu.md#mdu1-vr4300-multiply-and-divide-timing)
reaches +75 Count with the original observer. Each final
batch reports 1,374 rows with 253 expected skips. Targeted
`RUN 1596` takes 144.88 ms including overlay load and cleanup,
with 141.69 ms inside the guest.

The addressed handoff SHA-256 is
`ad7c4555fa1aea6ffc6d8dc9cf87319c640c03f2604ec21462e064c722bd6854`.

## CRP2 crossed CPU rows during mapped raster service

Two independent NTSC direct SummerCart64 boots of
`ca5712fa60f55aa12f48cb00118453bf258965e955d4606de2d87e1f071c8d3f`
pass all 32 visits. The packet hashes are
`228b743f9b80a89e5d8e265d68532dffbd27e82f28ccfe9e8552a6202e4ee578`
and
`89f5a1df93a19adf2489ec5f70a2ccf8adaffb03ebfd471d4582ea1f842f0ff5`.
Both use the same isolated EEPROM seed and four-port neutral receiver
and remain powered off for at least 91 seconds.

The four physical demand addresses are `0x422800`, `0x424800`,
`0x622800` and `0x624800`. On both boots a same-value store sets
RI bit `0x1000` at each A address and `0x4000` at each B
address. The cache tags, final backing words, SP and VI state,
and acknowledged raw DP interrupt pass on every visit. The
command and surface hashes reproduce the original CRP1 wide
and NOP lists. CRP1 and DFC1's installed code templates remain
byte-identical at their original linked addresses.
[Setup and decoder](../rdp.md#crp2-crossed-cpu-rows-during-mapped-raster-service)

The 48-Count sampler runs exactly 1,024 demands at
`0x801ea1fc` in each arm. Both full boots retain common VI
launch, CPU opening and midpoint ages in every quartet. The
midpoint is at half-line 236 with CURRENT `0x500230` for the
wide draw and terminal `0x500a08` for the NOPs. The NOP
terminal and IRQ events are already positive at that cut.
Their intervals span from END issue to the first sample.

| Phase-matched contrast | Sum of CPU access brackets, Count | Terminal CURRENT, Count | Raw MI.DP, Count |
| --- | ---: | ---: | ---: |
| Wide single-bank clean minus resident | +28,037…+29,670 | +8,689…+10,893 | +8,186…+10,888 |
| Wide crossed clean minus resident | +23,674…+24,140 | +5,873…+7,564 | +6,010…+7,432 |
| Wide crossed minus single with resident controls | −5,725…−4,343 | −3,998…−1,125 | −3,983…−1,393 |
| NOP crossed minus single with resident controls | −4,180…−3,634 | unresolved | unresolved |

The hardware wide single-bank runs have 16–681 openings
at least one full period late, versus 3–7 when crossed.
The resident runs have zero. Every treatment completes all
1,024 demands, so the wide IRQ difference corresponds to
5.44–15.56 fewer master ticks of displacement per load
when crossed. That ratio combines the effects of the CPU
requests and concurrent raster and scanout service.

Under sealed lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`,
both references complete all 32 full and all three compact
visits with timing flag `0x40` only. The exact full packet
hashes are
`519183a91de19e12058cb54ddb34ef7bf87e081b73ab750fe2641bed078f960d`
in Ares and
`3dbc6c5f91fb4de05b79d9553d35e2c952640205275ef757221f867b9b00cee3`
in Mupen. The crossed placement reduces the wide accumulated
CPU access brackets by approximately 2,046 and 4,706 Count
respectively. Their signed IRQ intervals all include zero
and neither records late opens. The wider scope retains the
RI endpoint words alongside the signed comparisons.

The first six-arm Default selector passes on original hardware
with packet `778f4c96475d301fefb8d3ae4c6c359bd4094c85a50c5ddfb5d6316a1f3579c9`
and takes 221.79 ms inside the guest. The three-arm selector
keeps Single A, Crossed A and their shared resident arm.
The full scope retains both placements and both visit orders.

The first integrated cartridge exposed a timing assumption in
#380's receive-then-VI boundary arm. Its receive fill took
12,813–13,054 Count, versus 8,886–9,067 on the same-lease main
cartridge. Pixel, cursor and acknowledge guards all passed. Closing
only VI_V_START still gave 12,819–13,063 Count and left the ordering
failure. The revised arm offers the draw at +256 Count from the same
half-line 518 edge and keeps the token queued for 6,800 Count after
the graphics receive. It retains the raw VI, acknowledgement and
queue-order checks. Two targeted hardware runs put the raw VI edge
1,288–1,473 Count after receive and 5,383–5,598 Count before token
consumption across all six boundary visits.

The integrated ROM SHA-256 is
`4bc69097414bf77ed3e3ba2cb2af4c020620b2b850ce2f9f3c38bd008c8ba2b7`.
Cold Default, warm `ALL` and `SHUFFLE 1` each complete 1,375 rows
with 253 expected skips. #1597 passes all three visits and #380
matches with zero deviation in each batch. Targeted `RUN 1597`
takes 136.58 ms including overlay load and cleanup, with 121.48 ms
inside the guest. The host suite runs 170 tests with nine optional
skips.

The candidate measures −252 and −249 Count in cold and shuffled
#822, within the previous console excursions of −257…−249.
Its timed load windows are unchanged. Only the launch-marker
address changes in the linked sampler. Warm #1556 reaches 45 Count
with the same installed sampler bytes as exact main. An earlier
exact-main run also returned 45 Count with those bounds.
Same-lease main `09557e07` completes 1,374 rows in each order with
253 expected skips and zero issues. It measures −222, −206 and
−222 Count for #822 and 1 Count for #1556 in all three batches.
[Earlier #822 results](#mwf1-mixed-cpu-walk-with-frozen-and-live-graphics-service)
and [earlier #1556 results](cpu.md#dph1-dirty-refill-return-and-page-handoff)

The addressed handoff SHA-256 is
`12617c397871953d68383dd0ff49e01781dede012b7d1551a9d599cc23dbfd50`.

## CRP3 dirty refill pairs during mapped raster service

Both cold direct-SummerCart64 boots of
`a2c4fc6644ec4ce3420d60900ec1940361753692dd52106afc29b98ec10e1e3c`
pass all 24 visits. The [#2443 workload](../rdp.md#crp3-dirty-refill-pairs-during-mapped-raster-service)
reuses the wide CRP2 list, scanout and four measured address placements.
Every arm executes 1,024 loads and stores at a 96-Count cadence with
zero whole-slot overruns. The exact fill target reads and backing markers
verify the cache treatment. All hardware visits read CURRENT `0x5002d0`
at the midpoint on half-line 268 while raw MI.DP remains clear.

| Placement | Dirty minus clean CPU access sum | Dirty minus clean terminal CURRENT | Dirty minus clean raw MI.DP |
| --- | --- | --- | --- |
| Single A | −4,055…−3,791 | +1,523…+2,704 | +1,529…+2,826 |
| Single B | −3,929…−3,654 | +1,393…+2,447 | +1,784…+2,311 |
| Crossed A | −150…+232 | +2,802…+4,111 | +3,064…+3,719 |
| Crossed B | −562…+38 | +3,312…+5,261 | +3,320…+5,000 |

Values are CP0 Count. The intervals come from matched END and first-load
windows within each reciprocal visit and boot. Moving from the same-region
pair to the crossed pair lowers resident-referenced dirty terminal CURRENT
by 1,253–4,250 Count and raw MI.DP by 1,395–4,367 Count. The CPU bracket sum
and the terminal raster displacement measure separate effects.

On an earlier scored cold boot the reverse Crossed A clean endpoint moved
627–910 Count later than on its paired boot. The matched reverse A quartet's
crossed-minus-single dirty increment became −411…+155 Count at terminal
CURRENT and −781…−242 at MI.DP. Work, late slots, launch windows and midpoint
CURRENT still agreed. The in-ROM score uses the repeatable dirty increment
within each placement and the total dirty delay relative to resident for the
crossing contrast. The raw comparison retains the variation in the smaller
second difference.

Both pinned CRP2 reference emulators complete all 24 rows with the functional
guards intact. Their dirty-minus-clean terminal and MI.DP intervals include
zero at every placement and they fail the in-ROM timing checks. The console
captures and emulator packets share the exact scoped ROM.

## SRA1 destination read-ahead in a blended span

Both independent NTSC SummerCart64 ROM-direct boots pass all
180 visits of `2864605c9b59692a5592b9d933de1de9ff4b71c175708bc2b656967c80934c7c`.
They report packet SHA-256
`7e260844f4e933bd9f3f25f5e3abf3f0608f80ac2dab5f553f7af2f967c04015`
and
`aa9607fdd8dc591cb498393c19c6e310916b5d94ef60ae170f0406862fd0e1c0`.
Both use the same 4 Kbit EEPROM seed and verified four-port
neutral receiver, and remain off for at least 91 seconds.
[Setup and packet decoder](../rdp.md#sra1-destination-read-ahead-in-a-blended-span)

The tested physical words are `0x50cdb0`, `0x50d030` and
`0x50d2b0` at X=24 on rows 31–33. The solo CPU SW visits give
the replacement blend, original blend and unblended replacement
for all six row and width combinations in both orders. The dry
and preseed controls differ even at the same draw position.
On row 32 their words are `0x78d77895` and `0x6a2161df`, and
the unblended replacement is `0x03ff03ff`. The immediate neighbor,
masked color and depth hashes and outer guards match their controls
in every visit.

The 896-byte sampler is installed at `0x801ea000` with the DPC END
store at `0x801ea150` and the color store at `0x801ea2c0`. Both boots retain
the same common END aperture of 580–611 Count after the edge.
VI_CURRENT is 192 at the opening and 202 at the end of the timed
visit. All RI endpoints are `0x007f3634` and `0x007e3634`.

These bands are in Count from the mapped END. The two store columns
use the SW issue and return stamps for successive final color classes.
The last column uses independent read-only visits. Their recorded launch
apertures overlap within each comparison. The MFC0 after SYNC remains a
separate raw stamp. The CPU write buffer makes the store-side crossovers
measurements of the issuing CPU's window.

| Width | Row | Replacement to original blend | Original blend to unblended replacement | Read-only publication |
| ---: | ---: | ---: | ---: | ---: |
| 48 | 31 | 2,304–2,357 | 2,394–2,447 | 2,424–2,523 |
| 48 | 32 | 2,444–2,507 | 2,534–2,570 | 2,504–2,586 |
| 48 | 33 | 2,564–2,607 | 2,634–2,670 | 2,619–2,673 |
| 96 | 31 | 3,844–3,907 | 3,904–3,967 | 3,904–3,993 |
| 96 | 32 | 4,034–4,107 | 4,104–4,155 | 4,084–4,151 |
| 96 | 33 | 4,204–4,262 | 4,259–4,295 | 4,227–4,312 |

The wider draw shifts the first crossover by +1,487…+1,698
Count at the same row. Adjacent rows shift it by +57…+263 Count
within a width. The 48-pixel row 31 publication interval follows
the effective first crossover by +67…+219 Count. Other rows
have smaller resolved gaps or overlapping endpoints.

The extra row-32 visit reads the raw replacement by +2,541 Count
at 48 pixels and +4,137 Count at 96 pixels. Both still settle to the
original blend, exactly like their plain-store visits. This witnesses
CPU-visible replacement while the original-background blend remains
pending. The CPU brackets leave the RDP's internal request time and
span-buffer occupancy unresolved. Raw terminal CURRENT is bracketed at
35–120 and 35–118 Count. Raw MI.DP follows at 4,881–4,957 and
8,088–8,165 Count respectively.

Both selected references complete all 180 full and five compact
visits with the functional guards intact. Under reference lock
`37542ed30d5f9c2749276aac8131ca6f44c7e8b840c49c01f376814648729437`,
Ares produces the replacement blend at all 84 fine store cuts and
Mupen produces the unblended replacement at all 84. Their final full
packets are
`b12b1b6dc561fe3b2f3739db847ac1026a2078fa89a254a1bca1cc08f551ec3e`
and
`51860ec27c7fdde0b14111ff5b64afe5d6e462b19779040ca070a3e6af37259b`.
Ares's wide IRQ age is 14,213–14,295 Count. Mupen's first raw MI
sample is positive by 38 Count at both widths. Both fail the new
timing grade. Their censored endpoints remain in the decoder output.

The integrated ROM
`56dbc83c4cf481de1eb1e2786744a64dc0cccc92fa2f1289c6051582b3a9ae75`
passes #1598 in cold Default, warm `ALL`, targeted `RUN 1598`
and `SHUFFLE 1`. Each full suite completes 1,376 rows with 253
expected skips and zero issues. Default's five wide middle-row
visits cover the replacement blend, the original blend and the
settled replacement. The independent load supplies the dry color
control. The targeted case takes 184.77 ms including overlay load
and cleanup. The host suite runs 170 checks with nine optional skips.

The addressed handoff SHA-256 is
`c7416e5063ab24ec45fe1ab12b43f85a16fd794e501c4ec82812cd8444f934c6`.

## PCR4 CPU refill opening at the final SP parcel

On-demand #2412 passed 288 visits on each of two independent direct
SummerCart64 NTSC Expansion Pak boots. The scope ROM SHA-256 is
`f02e61393aab0c85881a88d3047e50a92c2c7b2c8286953f85d4f5cfcb9c8deb`.
Addressed request SHA-256
`6bfd359e091c8530a6ba07f6fb8ad33f7ed2a8fb5720ea2b8329d690a12fb092`.

PCR4 installs the same 2,048 CPU and 1,556 RSP instruction bytes as
PCR3. The release write and demanded LW are at `0x801ea104` and
`0x801ea59c`. The RSP read offer is at IMEM `0x5d8`, it transfers
320 bytes from physical `0x460000` to DMEM `0x400`, and DPC stays
parked at `0x500000`. The CPU reads physical `0x422800`. The
warm, dry and live clean-miss arms retain their cache tags,
pre-release primer, payload, Cause.IP2 BREAK bracket, and MI.SP/ACK
checks. The sweep repeats both visit orders.

| Gate and scanout | Result on each console boot |
|---|---|
| Closed, all three gates | Clean live loads took 29–30 Count with eight positive BUSY polls. Dry took 22–23 Count. |
| Visible, +0 | The warm worker always recorded eight polls. The live refill could finish on the short or long path at the +83 opening. |
| Visible, +8 | All 28 live refills used eight polls. Raising the nominal LW opening from +77 to +89 reduced the load from 59 to 47 Count. Actual closing brackets all fit within +134…+138 Count of release. |
| Visible, +16 | 24 of 28 live refills took the fifteen-poll path, with closing brackets within +125…+129 Count of release. At the +83 opening, all four refills took 44 Count. The remaining four refills took the eight-poll path. |

The earlier 20 VI brackets precede the five PCR3 brackets and
line-192 launch anchor. Joint line and field fits put the absolute
line-192 edge in brackets 14–22.27 Count wide. In each capture,
shared-field fits bound all 72 adjacent-cut differences in LW
opening to brackets 2.97–3.92 Count wide, including Count
quantization. The corresponding release differences have
8.97–9.92 Count of uncertainty. The tighter relative fits and
matching endpoint RI readings support +6…+8 Count live-minus-dry
in the closed controls. Under visible scanout the broad beam
brackets still admit same-RI live/dry pairs. The tighter relative
fits admit zero such pairs there.

The three short returns at the +0 gate and nominal +83 cut actually
opened about 5–13 Count earlier than their adjacent nominal +81
visits, whose returns were long. The SP release also moved 4–18
Count earlier on the fitted field clock, despite the shared
programmed gate. Those adjacent comparisons have different RI
snapshots. The repeatable closing bands identify two completion
states. The ordering of video readiness and CPU admission remains
unresolved.

The exact PCR4 cartridge ran on the PCR3 reference lock
`071f8a3e046e4f264cbe7005a1e2884554061b29b94b4d06538467bd1c8180e4`.
Both native stacks pass 288 functional visits and miss the timing
grade. Visible Ares live refills take 25 Count with nine BUSY
polls. Mupen takes 25–26 Count with zero polls.

The first-to-last hardware interval is about 4.89 seconds before
setup and cleanup. The case stays on demand. Two release gates
with all three controls in both orders already require 12 field
visits before VI preparation or a closed anchor. A single
representative field would also lose the observed phase split.

The exact console mailboxes, signed comparisons, emulator
receipts, ROM, ELF and source bundle are filed in the validation
archive under the scope ROM hash above.

The integrated console ROM SHA-256 is
`79794ed5d36957cb405123eacff5be5d089299f326d265262bfc7c5fd3612532`.
Cold Default and warm ALL each reported 1,384 rows with no
failures, unexpected skips or verdict changes.

## SRC1 fixed-device CPU/SP row crossover

Two direct SummerCart64 boots of
`ed2469b15e22829179a04ede40c4deef117e87609afeed5745ff26132f9ee9c6`
pass both reciprocal orders, 164 visits per boot. The raw packet
hashes are
`87c150e42ef7fd136df569d843a455596d6840047799cef2163c5ea2e4a7cf64` and
`865e02d0597cfa84c03bd5f4bf4dd88a4bb7b69a1d6bdba3cebb9e0cab9ac011`.
The console archive is keyed by the integrated ROM SHA-256.

#1596 parameter `00000002` keeps the clean CPU refill at physical
`0x422800` and one 8-byte RSP read at `0x722840`. VI uses the
settled closed window. A sampled RI bank edge precedes all six
primer loads. The final SP and CPU primer openings target 96 and
52 Count before release. Each history changes only the order of
the two clean same-device row accesses that follow its neutral
primer. Record and match the actual final primer and CPU opening
brackets as well as the RI samples.

An isolated CPU refill takes 18–19 Count warm and 22–23 after
displacement. Across the phase-matched solo controls, displacing
the CPU row adds +3…+4 Count and displacing the SP row adds one
BUSY poll. The SP-only control keeps the clean CPU alias and
annuls memory access at the same CPU slot.

| Cut | CPU opening from SP release | CPU joint minus own solo, SP row warm / displaced | SP joint minus own solo, CPU row warm / displaced |
| --- | --- | --- | --- |
| 88 | +45…+50 Count | 0 / 0 Count | +2 / +2 polls |
| 92 | +47…+52 Count | −1…+1 / −1…+1 Count | +2 / +3 polls |
| 94 | +49…+53 Count | +7 / +11 Count | 0 / 0 polls |
| 98 | +51…+55 Count | +5 / +9…+10 Count | 0 / 0 polls |

For slot 92, in the independent word-only visits the joint SP
destination remains old at RSP slot 22. The corresponding SP-only
visit has the new word at that slot, including with its row
displaced. The word-only CPU openings, including the allowance
between the Count stamp and LW, end by +54 Count. The RSP cannot
reach the slot-22 sample before +57 Count from release. The CPU
opens before a confirmed old-word sample and its duration stays
within one Count of its matched solo. These measurements support
overlap while the SP data is pending. At slot 94, displacing the
SP row adds +4 Count to the CPU's joint-minus-solo contrast.
The word-only visits already see the new word at the slot-22 tap. This constrains delay
propagation at the later opening. The observations leave the
precise admission clocks and physical arbitration mechanism open.

The separated controls at slots 40 and 140 keep the CPU within
one Count of its solo duration and SP at its solo poll count.
The ROM grades the solo penalties, the two central contrasts,
the separated controls and the independent word-only witnesses.
The 164-visit scope takes 2.75 seconds including setup and cleanup.
One representative paired block needs at least 18 field-aligned
visits to cover both openings, the three row histories and each
requester's solo baseline. At one field per visit this exceeds
the six-frame Default budget. The existing SPC2 Default control still
exercises the short-packet crossover.

[Fixture and decoder](../rdp.md#src1-fixed-device-clean-row-crossover)

The selected ares run completes all 164 visits and reproduces a
+3…+5 Count solo CPU penalty. Its SP solo poll count is insensitive
to row displacement and it misses the joint crossover. Selected
Mupen reaches VI halfline 192 and expires at the RI bank-edge
gate before SP release. The two native raw packets, cold mailbox
ROM and exact reference lock are in the console archive.

The same source passed cold Default and warm ALL on original
hardware, each with 1,406 rows, 257 expected skips and no verdict
changes against the archived main batches.

## OTP1 split-plane opaque taper

Two cold original-console boots passed all 112 visits and kept
the DSW3 settled coverage for both mode words. The 12-row and 24-row
all-pass footprints write 62 pixels in 25 qwords and 128 pixels in
50 qwords, respectively. The alternating near/far clear writes 31
pixels in 21 qwords and 64 pixels in 44 qwords. The all-reject and
byte-matched NOP streams preserve the seeded planes. Each condition
passes the plane guards and IRQ/ACK checks. All intake cuts and
single-command terminal cuts are already satisfied at the first poll.
[Fixture and decoder](../rdp.md#otp1-split-plane-tapered-depth)

For the 16-draw all-pass opaque train, raw MI.DP intervals give
16,408–16,714 Count for the additional 12 rows, or 85.46–87.05
Count per additional row. The 15 additional draws
on the tall taper, after subtracting the byte-matched NOP
difference, cost 27,151–27,663 Count, or 1,810–1,844 per
additional triangle. These increments include overlap between
consecutive primitives. Across both modes and orders, the
added-row service exceeds the byte-corrected short train by
3,631–4,242 Count. The ROM scores the resolved ordering.

All mode-only raw MI.DP intervals span zero. The reverse-order
mixed 24-row train has a mode-only terminal CURRENT difference
of +85…+303 Count in one capture and −204…+14 in the other, with
overlapping launch apertures. The reference-mode terminal cut
moves three polls between those captures. The initial CURRENT
cut and settled planes agree, and both captures pass the scored
terminal comparisons.

The source-matched ares and hash-matched Mupen builds preserve the
surfaces, guards and phase witnesses across all 112 visits on the
scored ROM. Their tall opaque pass trains add about 73–74 Count
per row. In both models the added rows take less time than the
byte-corrected short train, and the ROM reports lower endpoints of
−2,033 and −2,709 Count, respectively, against the minimum of +1.
The archived END-band trace has 439 opaque draws still in flight.
Its FullSync latency includes the work left at the handoff as well
as the modeled service costs.

The original-console DSW3 holdout passed all 80 visits. Its command
hashes, geometry, color and depth hashes and masks, guards and IRQ
witnesses matched the archived DSW3 hardware control.

The five-visit Default row passed on a cold mailbox boot. The
normal warm `RUN 2484` path reported `TIMING_MATCH` in 176.617 ms
against the 200 ms USB budget. The seven-visit pilot took 211.041
ms. The full scope keeps both list lengths and all depth cases.

## RRC1 RDP request-class witnesses

Two independent direct SummerCart64 NTSC Expansion Pak boots passed
all 1,176 visits in each #4026 reciprocal scope. The decoders find the
same schedules in both packets. The #4026/3 compact capture passed
52 visits, and the unselected ROM's Default preflight returned MATCH
in 105.1 ms from USB RUN to test end. The guarded Count opening is at `0x80216160`, DPC END at
`0x80216188`, the CPU/SP access slot at `0x802161d8`, and the
one-shot observer at `0x80216214`. The fixture's physical reference is
the guard's DPC origin. Both scopes used stock refresh with BANK
masked, `0x007e3634`, and stopped VI with `H_START=0` and
`V_START=0x03ff0000`.

| #4026 scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| Forward | `ee190746d087b32c16f4b518c646187bc15956b1aa5fe97baf90aa29e1ee776a` | `6142aab247eb9a25d9e505876231a41ea0064b1035b0fd8def6f7b55caad90af` |
| Reverse | `1d66798a28a1ab4c235134a501791a3cbac6a5eff77ed341bae5fa6549cc14aa` | `7e415e3b2ad1f61c3c6fae78e869b7d9758adb6036f14b7e4399a91fa26e5a7a` |
| Compact | `fa24c55d407e23e4d2f5887e8104ce31b01e785a72cca645ea1558916937788a` | `a6f5e81f3a01b1c0915a6c839e75d1c6bb2e6f288fc688385a5e24356b07a19c` |

The early CURRENT samples at +14…27 Count had reached the mapped NOP
and LoadBlock END in all eight reciprocal samples per client. The same
cut remained within the triangle on every color and Z arm. At the
+67…79 Count cursor cut, 39 of 40 raster samples had reached END. The
started-raster controls sampled the whole triangle at CURRENT with
PIPE_BUSY set in 79 forward and 80 reverse visits. The corresponding
writer probes could still read the old surface words. The two
observations give independent evidence for command intake and useful
memory visibility.

The texture mask accumulated zero timed TMEM counter ticks in the
quiet, CPU, and SP cohorts. The isolated LoadBlock usually took 52 TMEM
ticks. One reverse quiet visit measured 96 against a matching forward
52, while the BANK endpoints differed on reverse and matched on
forward. A reverse SP visit measured 110 against a forward 52 with
identical recorded BANK endpoints in both visits. Those endpoints
leave the time of an individual refresh transition unresolved. The
counter deltas stay observational.

The live tag store accepted at +7…9 Count supplied the new first
texture word. The +59…61 Count store left the old word in the loaded
tile. The same two cuts both supplied the new input to the first
framebuffer blend and Z compare. For the later raster parcel, the
+407…409 Count tag store still affected the blend and the depth
comparison. At +857…859 Count the Z test used the old depth and the
framebuffer preserved the raw CPU red store. The late framebuffer
sample classifies the final writer at that word and leaves the
framebuffer read edge open.

Both boots observed the old framebuffer and Z destination words in
the +112 Count CPU and SP arms. At the later +400 Count cut, the CPU
result windows were +407…425 for color and +407…449 for Z, and the
separate SP first-local-word sample was +432…447 for both. The color
word was new and the Z word was old in every placement. Both targets
were new in the +850 Count CPU and SP arms. The pairs used the same
target addresses and raster geometry, with the color plane preserved
between the three Z modes. This distinguishes client publication
windows under the tested modes. The individual first RDRAM service
edges and a shared physical-bank mapping remain unresolved.

The pinned ares and Mupen64Plus stacks passed the deterministic
checks on both exact scope ROMs. Ares differed in 44 data-witness
visits per scope. The +52 Count texture store still supplied the new
word and the +400 CPU probe in the color-write arm still fetched the
old color on ares. Mupen differed in 117 data-witness visits per
scope, including the +400 CPU probe in the Z-write arm, which
fetched written depth on both replays.
Ares executable SHA-256
`56d0453e5839ee0d87f7e00b50f76f6812b56c87735f595f70ed95d38d5e1c36`
and Mupen core SHA-256
`049853d102da00754caf6e3ba1946d01a5f3d740177250b37fa2eded3178cdce`
identify the engines. The packets and reference lock retain the
firmware, frontend and plugin hashes.

The #2425/1 LCP4, #1487/4 JRA1 and #1507/50 RHG1 holdouts passed
384, 160 and 1,152 visits respectively. The host suite ran 478 tests
with 42 optional skips.

The exact ROMs, request SHA, signed apertures, and host and holdout
receipts are in
`Accu64Validation/runs/rdram-rdp-request-class-grants-e33cd672a3e4-scoped/`.
[Fixture and scope selectors](../rdp.md#rdram-service-witnesses-for-rdp-request-classes).

## RTI1 tagged RDP operand and output publication cuts

On two independent reciprocal direct SummerCart64 NTSC Expansion Pak
boots, #4042/1 and #4042/2 passed all 1,444 visits apiece. #4042/3
passed 64 compact visits, the warm Default row returned MATCH in
122.915 ms under the 200 ms budget, and the unchanged #4026/1 RRC1
holdout passed 1,176 visits. The host suite ran 481 tests with 42
optional skips.

| Scope | ROM SHA-256 | Raw packet SHA-256 |
| --- | --- | --- |
| #4042/1 | `875f784a7fd3205ae5f2124405354ebcfcaf68687bcb655cac366d2f96f9e24f` | `9377f02df9b9dc31a50d211a5a6f7899eab23782879fd4d6b5f3946716464700` |
| #4042/2 | `ee2f65ad4c82f442e271c15e66ff5befd171bbe78340462e6e7885f4ecf4be7b` | `9943bf7364ab46ce15b4a2f1f6e0c8c7438a99f89fb300a053e3dd06f121e87d` |
| #4042/3 | `838b150e91f85f35b92ad08219f915cf67c5bfaeb275b2dfb0eb9aad77a91693` | `6194c62a92f2d48f2b3efafe655ce2c6147f4d197a6eafd3ec4610a1d3e1275c` |
| #4026/1 | `6ff32f7f9e95be74c69cece0e1b6ef2991f550c6f9f38475f82a2d0d3c48c841` | `08a78d032b4dc49e88c000c51372f2a5c6abe5a1e5d8bff29b354fa3fad6a9f6` |

| Operand | Parcel | Last offer yielding new input | First offer yielding old input |
| --- | --- | ---: | ---: |
| LoadBlock | First | +32…36 | +34…38 |
| LoadBlock | Later | +54…58 | +57…61 |
| Blend memory color | First | +54…58 | +59…63 |
| Blend memory color | Later | +519…523 | +527…531 |
| Z compare | First | +54…58 | +59…63 |
| Z compare | Later | +612…616 | +622…626 |

These are CP0 Count brackets for the CPU SP_WR_LEN offer relative
to the DPC END offer, with the same operand classification on both
halfword lanes. Both sides of each later transition have a matched
tagged CURRENT=END cut that precedes WR_LEN on both guarded phases.
On each boot the CURRENT tap at one last-new phase for LoadBlock
and one last-new phase for blend changes the settled operand. The
matched cut establishes intake in its own visit. The quiet operand
classification comes from the unobserved visit.
For the first blend and Z transitions, only the old-input side has
that matched proof. The first LoadBlock transition leaves the
intake ordering unresolved. Separate donor probes constrain what
was visible to the sampler and leave the internal RDP read edge
and read/read order open.

Both cold boots contain five matched disjoint/off pairs with
different observed colors and the same settled old operand. In
the later Z pair, the disjoint write was offered at +637…641.
The disjoint cut at +674…694 still saw clear color and the quiet
cut at +674…699 already showed the shaded result. The separately
bracketed output windows give a signed disjoint-minus-quiet interval
of −25…+36 Count, leaving the publication shift and the contribution
of the read aperture unresolved. Adding an in-window observer also
changed final operand selection at four matched points on each boot.

Ares fails 28 operand or data visits and Mupen64Plus fails 16 on
each exact reciprocal ROM. At tagged no-observer cuts, ares always
selects the new operand. Mupen64Plus always selects old texture and Z
and leaves raw red in the blend. The new hardware grade is unchanged
by these native discrepancies.

The raw packets, request SHA-256, controls, signed comparisons,
native component hashes and earlier calibration misses are in
`Accu64Validation/runs/rrc1-tagged-raster-input-cut-cfde4b25f333-scoped/`.
[Fixture and selectors](../rdp.md#tagged-rdp-operand-and-output-publication-cuts).
