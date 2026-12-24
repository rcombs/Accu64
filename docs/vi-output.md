# VI coverage and filter output fixture

Default rows 2700–2707 verify a controlled source chart and VI state on
an NTSC console. Their capture parameters hold that chart on the actual
video output for optional local visual comparisons. The result row grades the source,
coverage witnesses, register programming, field progress and restoration.
The N64 cannot read back the analog cable. Inspect filter appearance locally
using captured video; it is not part of the graded verdict or a merge gate.
USB framebuffer screenshots bypass these filters.

The [horizontal window measurements](vi-output-blanking.md) use a
[Gray-code chart](vi-output-blanking.md#reading-the-gray-code-chart)
to locate the first and last visible source pixels.
They show how X scale and offset change the minimum visible width.

The [bank and timing experiments](vi-output-banks.md) use additional
on-demand parameters to compare actual scanout with stopped storage
when writes are inhibited or memory is busy. Try the [CPU moving
bar](vi-output-banks.md#try-the-moving-bar) with `RUN 2703 00000b40`.

Default row [2721](vi-output-banks.md#what-still-fetches-while-the-screen-is-black)
checks how selecting type 1 before or during active video changes
memory traffic. Use `RUN 2721`, then `RAW 2721`. It has no display hold.

[Tests 2708–2710](vi-replicate.md) inspect the internal VI line buffer
through its diagnostic port. They grade which words survive scanout,
including the data behind the unexpected center band in 2703.

| IDs | Source | VI AA modes |
|---|---|---|
| 2700–2703 | RGBA16, including hidden coverage | 0,1,2,3 |
| 2704–2707 | RGBA32, three visible coverage bits | 0,1,2,3 |

Mode0 always fetches extra lines for AA/resampling; mode1 fetches them when
needed. Mode2 uses resampling without AA; mode3 replicates pixels. The
source is160×60, scaled to the ordinary320×240 NTSC active window with
X/Y increments256/256. This keeps a fully checked fixture in the Default
budget while exposing resampling at different horizontal/vertical scales.
Timing geometry stays fixed when changing filters or source format.

Eight source columns carry stored coverage0 through7. The chart contains
a white coverage-witness band, sixteen grayscale levels, primary-color
patches, horizontal and vertical one-pixel stripes. Its top band encodes
`0x80 | (profile << 3) | (id - 2700)`, least-significant bit on the left.
Each bit occupies one column. The fixed high bit is white. This visible
identity accompanies the USB marker, so a stale capture or a screenshot
of the results menu cannot stand in for the requested profile.

The RDP constructs both source formats. Fill mode first clears visible
color and hidden RGBA16 coverage. Nontextured primitives use direct
Primitive RGB, exact forced-blend coefficients, alpha-times-coverage and
WRAP storage. Alpha32,64,…,224 yields counts1,…,7; alpha255 yields count8
and stored coverage0. Each patch starts from the cleared source, with no
overlap. Rendering is complete before scanout begins. Every submission
checks completion, START/END/CURRENT, idle status and DP IRQ assertion/ack.
No RI reads occur in the completion loop.

Every source word, unused tail word and prefix/suffix guard is compared
before scanout, after scanout, and after the coverage witnesses. Each full
image contributes one exact aggregate verdict; any mismatching word also
retains its index and actual/expected values. All words must match.
The raw packet retains the entire first two images, not only checksums.

After capture, eight destructive white-pixel draws expose memory coverage
through the blender's memory-alpha input. Primitive DZ encoding15 controls
the shifters with Z comparison/update disabled. The output is
`memory_RGB × (stored_coverage + 1) / 8`, followed by native color packing.
For RGBA16, the eight red fields must be3,7,11,15,19,23,27,31. This observes
both hidden bits as well as the visible bit. RGBA32 uses full eight-bit
channels. ZAP stores coverage7 at those pixels. The final whole-image check
allows exactly those eight changes. The witnesses run after the physical
capture window, so they cannot contaminate its chart.

The fixture saves all programmed VI registers, stops scanout, and crosses
an empty field before exposing the source. It checks thirteen programmed
registers, observes two completed fields, and verifies unchanged state
before stopping. Cleanup restores VI, DP ownership, MI mask and CPU Status;
restoration contributes to the same ROM verdict. All working state uses
named scratch and the owning overlay.

| Parameter | Meaning |
|---|---|
| omitted | Short Default check, all four filter flags off |
| `00000001`–`0000000f` | Short check with the indicated filter profile |
| `00000100`–`0000010f` | Capture profile, READY then180 additional fields |
| `00000110`–`0000011c` on 2703, `0000011d` on 2707 | Set up a known retained band and hold for 300 fields |
| `00000120`–`00000123` on 2707 | [RGBA32 replicate boundaries](vi-replicate.md#rgba32-boundary-comparisons) after a magenta primer, 300 fields |
| `00000124`–`00000126` on 2707 | [RGBA32 color primers](vi-replicate.md#choose-the-retained-rgba32-colors) at H start 56 |
| `00000130`–`00000133` on 2703 | [RGBA16 replicate boundaries](vi-replicate.md#rgba16-boundary-comparisons) after a tagged primer |
| `00000134`–`00000135` on 2703 | [Solid guard replacements](vi-replicate.md#solid-guard-replacements) following 2702 |
| `00000136`–`00000138` on 2703 | [Complete and partial writes](vi-replicate.md#which-lanes-commit-the-group) to the stopped buffer |
| `00000200`–`0000020a` | Horizontal charts and controls, 300 fields |
| `0000020b`–`0000020d` on 2707 | Both [horizontal margins](vi-output-blanking.md#where-the-capture-clips) together, 300 fields |
| Selected values from `00000303` through `00000751` | [Window sweeps](vi-output-blanking.md#reproduce-the-window-experiments), 300 fields |
| `00000a20`–`00000a2f` and `00000a50`–`00000abf` on 2703 and 2707 | [Live writes in both pixel formats](vi-output-banks.md#comparing-the-two-pixel-formats), 300 fields |
| `00000ac0`–`00000adf` on 2703 and 2707 | [Interrupt acknowledgement and pixel deadlines](vi-output-banks.md#timing-a-commit-from-the-vi-interrupt), 300 tagged fields |
| `00000ae0`–`00000aff` on 2703 and 2707 | [Live window and pixel deadlines](vi-output-banks.md#measuring-the-fixed-delay), 300 tagged fields |
| `00000c00`…`00000c0f` on 2707 | [Pixel type 1 and controls](vi-output-banks.md#what-does-pixel-type-1-do), five seconds or 300 fields |

Profile bits are1 gamma,2 gamma dither,4 divot and8 dither filter. All16
combinations are selectable for each row, including controls where a flag
may have no visible effect. The low-nibble filter rule applies through `0000010f` only.
All capture holds require explicit selection. The listed
options in `110…138` hold for 300 fields. Default and ALL run the
short checks.

For example, `RUN 2707 00000101` selects RGBA32/mode3 with gamma. Wait for
`ACCU64/1 VOSREADY 2707 00000101 0000330b 180` before requesting an analog
snapshot. Capture during that hold, then require the matching test END,
batch generation and passing result. Save `RAW 2707` afterward. Check the
visible identity byte0x8f in the snapshot. A missing marker, wrong identity,
late capture, absent frame or failed row invalidates the capture fixture.
Use a stable capture-device lock before the first profile and retain both
frames when taking a pair; never select only a favorable frame.

For ordinary coverage profiles with an unobscured ID strip, the
optional [capture checker](../tools/check_vi_capture.py) requires Pillow
and a chart bounding box established from a live control. For example,
`python3 tools/check_vi_capture.py capture.png --id 2707 --profile 1 --chart-box LEFT TOP RIGHT BOTTOM`
checks visible identity, the white band and a broad grayscale-span control.
It rejects placeholder images, wrong profiles and invalid framing. These
optional checks establish capture identity; they do not score filter pixel
accuracy or impose a capture requirement on the ROM tests.

## Reproducing the visual experiments

Use the normal Accu64 ROM on NTSC. In the results list highlight a row,
press **C-up** for Options, select the named variant or hex value and
press **A**. Left/right moves seven entries. USB accepts the same
selection as `RUN` followed by a decimal ID and eight hexadecimal digits.
Each run programs one hold. Wait for the chart to settle before recording
the display. A controller-only run needs no USB connection.

For example, send `RUN 2707 00000200` and wait for
`ACCU64/1 VOSREADY 2707 00000200 00003303 300`. Record native video
during the next 300 fields (about five seconds). Wait for the matching
result and `END`, then save `RAW 2707` before running another variant.
Use `python3 tools/check_vi_output.py raw.bin --check > raw.json`.
The [window chart](vi-output-blanking.md#reproduce-the-window-experiments)
measures edge positions. The [retained-band chart](vi-replicate.md)
shows how retained data affects the active picture. Retained pixels can
replace part of the visible identity strip. Use the selected pattern
and its matching RAW packet to identify those holds.

Both families save the incoming diagnostic address and 128 slots. Their
packets expose `banks.original`, `prepared`, `stopped` and `restored`
in diagnostic address order. The ROM checks restoration before resuming
the previous display. A passing result establishes the programmed
conditions and checked memory contents. Inspect light output separately.

## Raw packets

For ordinary coverage profiles through `0000010f`, `RAW` exports VOS1 version1. The final113,016-byte packet includes the
semantic verdict, ownership state, saved/programmed/restored VI registers,
field counters, eight coverage witnesses, two complete9,632-word source
images, and space for64 complete command submissions. Each556-byte submission
retains ten observations, its used length and128 command words. Normal runs
use47 submissions. [The decoder](../tools/check_vi_output.py) also reads the
earlier160×120 calibration layout. Capture profiles add180 field checks to
the388 checks in the short row. Complete pixel comparisons are aggregated
in those checks rather than counted once per source word.

VRB1 (115,072 bytes) retains the VOS1 chart and command lists for the final image and
appends the diagnostic address and four snapshots, then four bytes of alignment padding. The ROM checks the
prepared payload and the final data in both banks. The decoder's
`retained_words` field lists the 32 stopped lower-bank words. On the
replacement side of a boundary these come from the final scanout.
`--source-image` exports the 160×60 chart even when VI reads it with
pitch 320.

VHW2 (2,428 bytes) keeps the first 376 bytes of the header followed immediately by the
diagnostic address and four snapshots. The ROM compares every chart and
guard word before and after scanout. The packet records both hashes and
the pattern number in the witness area, with the tag in the profile word.
The decoder reports these and the window geometry under `window`.
There is no source image in this packet. Narrow RGBA32 replicate cases
also check the stopped banks as described in the window measurements.

The [scanout variants](vi-output-banks.md) use the same first 2,428
bytes as the window layout, with variant-specific witnesses and no
framebuffer export. Run `tools/check_vi_output.py` with Python to
decode the fields. All sizes include the header and four bank maps.

| Format | Bytes | Rows | Additional records |
|---|---:|---|---|
| VOB1 | 2,428 | 2707, 2703 | Source hashes in witnesses |
| VOC1 | 165,628 | 2703, 2707 | 300 visits, each with eight Count and VI words followed by a 128-word map |
| VOD1 | 242,428 | 2703, 2707 | 300 fields with 16 horizontal end offers, one pixel commit and one map each |
| VOI1 | 252,028 | 2703, 2707 | 300 fields with two interrupt acknowledgements, one pixel commit and one map each |
| VOR1 | 242,428 | 2703 | 300 fields × 40 actions, each recording start and end Count, address, data and CURRENT |
| VOP1 | 177,628 | 2704 | 300 visits, each with 18 timing and state words and room for a 128-word map |
| VOT2 | 23,424 | 2721 | 16 bursts in two fields |
| VOT2 | 93,600 | 2707 | 64 bursts, plus up to 300 pairs of type changes |

VOT2 keeps the 32-bit source word format in `bpp`. Use each
visit's `control & 3` for the live pixel type. Witnesses 0…7 record
initial MI_INTR, hold duration in Count, CURRENT after the hold,
MI_INTR after sampling, completed bursts, inner band control,
acknowledged MI_INTR and the number of timing misses. In 2721
witness 5 records CURRENT after changing the source instead.

After four padding bytes, bursts start at offset 2,432. Each
1,312-byte record contains initial CURRENT, opening and closing
Count, final CURRENT, MI_INTR, VI_CTRL, XOR of loaded words,
anchor Count and 320 Count stamps. For a running beam the anchor
immediately precedes the first matching CURRENT read. The decoder
lists delayed read endpoints relative to that anchor in `train`.
Bits 1…8 of `mask` mark occupied slots at dots 160, 224, …, 608.
Bits 0 and 9 flag earlier and later endpoints within the detection
window. See the [ROM checks](qualification/vi-output.md#scoring-type-1).

Only 2707 reserves band records, starting at offset 86,400.
Each 24-byte record contains entry Count, inner VI_CTRL, MI_INTR
before and after compare, exit Count and outer VI_CTRL. Static
settings request zero records. The decoder also accepts 93,600-byte
VOT1 packets. Those used padding in place of the anchor, sampled
MI_INTR before the bursts and had no timing verdict.

VOC1 witnesses 0…2 give the write mask, requested delay in Count ticks
and bank offset (0 or 64). The decoder adds the offset to 24 to give
`target_address`. Each map is taken in blank before reseeding.

VOD1 witnesses 0…3 give the first gate in Count, target address,
extended H_VIDEO and signed step (+1 or −1). Each 800-byte field
has two Count stamps bracketing CURRENT 42, then 17 records of
four words each. The words are Count just before the store, Count
after the ordered CTRL read, CURRENT and H_VIDEO. The stop CURRENT,
CTRL and 128 diagnostic slots follow. The [optical tag](vi-output-banks.md#measuring-the-fixed-delay)
selects one of these fields by zero-based index.

VOI1 witnesses 0…4 give the base gate, target address, MI mask
before the IRQ probe, restore flag (zero after cleanup) and live
MI mask. Each 832-byte field contains three 104-byte records for
CURRENT 42, 54 and 234, then stop CURRENT, CTRL and 128 diagnostic
slots. Each record has the following words in order.

| Words | Meaning |
|---|---|
| 0…1 | Opening and closing Count around the rising edge samples |
| 2…9 | Eight CP0 Cause reads. Words 0…9 are unused for the middle record |
| 10…12 | Consecutive Count reads just before SW and Count after the post-store samples |
| 13…20 | Eight CP0 Cause reads starting 16 CPU clocks after word 11 |
| 21…25 | Settled CURRENT, MI_INTR, Cause, VI_INTR and requested gate in Count |

The [scanout decoder](../tools/measure_vi_scanout.py) converts these
to **CPU clocks** and uses each optical field number to select the
commit. The XOR of the four digits is zero for VOI1 and 31 for VOD1.

VOR1 records zero in place of an omitted read. Use the operation mask
to distinguish an omitted read from a zero value. VOP1 uses witnesses
0…2 for the phase origin, target phase and port mode. In uninterrupted
modes 1 and 2 only visit 299 has a map. Mode 2 records a pair of live
reads in the first two reserved words of each earlier visit. The decoder
exposes these as `port_reads` and omits `line` on visits without maps.

Physical captures include the [entire signal path](vi-output-blanking.md#where-the-capture-clips).
Compare geometry, visible identity and matched filter contrasts in
the same setup. RGB samples include each stage of the chain.
Gamma dithering and analog noise can vary between fields. Preserve native
captures and report those variations. PAL/MPAL, interlace, high resolution,
arbitrary scale settings and analog-transfer tolerances are outside this fixture.

This is an independent construction prompted by PeterLemon's
[pinned CoverageTest](https://github.com/PeterLemon/N64/blob/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RCP/VI/CoverageTest/CoverageTest.asm),
which displays a static32-bit coverage image. No image or implementation is
copied. Primary references are N64 Programming Manual
[30.1](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro30/30-01.htm),
[VI management](https://ultra64.ca/files/documentation/online-manuals/functions_reference_manual_2.0i/os/osVi.html),
and [SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables12,13,19,20. See the [qualification record](qualification/vi-output.md) and
[paired video/USB source samples for emulator developers](vi-output-samples.md).
