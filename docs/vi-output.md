# VI coverage and filter output fixture

Default rows2700–2707 verify a controlled source chart and VI state on
an NTSC console. Their capture parameters hold that chart on the actual
video output for optional local visual comparisons. The result row grades the source,
coverage witnesses, register programming, field progress and restoration.
The N64 cannot read back the analog cable. Inspect filter appearance locally
using captured video; it is not part of the graded verdict or a merge gate.
USB framebuffer screenshots bypass these filters.

The [horizontal window measurements](vi-output-blanking.md) use a
separate chart to locate the first and last visible source pixels.
They show how X scale and offset change the minimum visible width.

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

Profile bits are1 gamma,2 gamma dither,4 divot and8 dither filter. All16
combinations are selectable for each row, including controls where a flag
may have no visible effect. Capture parameters are explicitly selected;
their roughly three-second hold does not run in Default or ALL.

For example, `RUN 2707 00000101` selects RGBA32/mode3 with gamma. Wait for
`ACCU64/1 VOSREADY 2707 00000101 0000330b 180` before requesting an analog
snapshot. Capture during that hold, then require the matching test END,
batch generation and passing result. Save `RAW 2707` afterward. Check the
visible identity byte0x8f in the snapshot. A missing marker, wrong identity,
late capture, absent frame or failed row invalidates the capture fixture.
Use a stable capture-device lock before the first profile and retain both
frames when taking a pair; never select only a favorable frame.

The optional [capture checker](../tools/check_vi_capture.py) requires Pillow
and a chart bounding box established from a live control. For example,
`python3 tools/check_vi_capture.py capture.png --id 2707 --profile 1 --chart-box LEFT TOP RIGHT BOTTOM`
checks visible identity, the white band and a broad grayscale-span control.
It rejects placeholder images, wrong profiles and invalid framing. These
optional checks establish capture identity; they do not score filter pixel
accuracy or impose a capture requirement on the ROM tests.

`RAW` exports VOS1 version1. The final113,016-byte packet includes the
semantic verdict, ownership state, saved/programmed/restored VI registers,
field counters, eight coverage witnesses, two complete9,632-word source
images, and space for64 complete command submissions. Each556-byte submission
retains ten observations, its used length and128 command words. Normal runs
use47 submissions. [The decoder](../tools/check_vi_output.py) also reads the
earlier160×120 calibration layout. Capture profiles add180 field checks to
the388 checks in the short row. Complete pixel comparisons are aggregated
in those checks rather than counted once per source word.

Physical captures include the console's DAC, analog converter and capture
card. Compare geometry, visible identity and matched filter contrasts in
that same setup; their RGB samples are not an exact digital VI oracle.
Gamma dithering and analog noise can vary between fields. Preserve native
captures and report those variations. PAL/MPAL, interlace, high resolution,
scale sweeps and arbitrary analog-transfer tolerances are outside this fixture.

This is an independent construction prompted by PeterLemon's
[pinned CoverageTest](https://github.com/PeterLemon/N64/blob/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RCP/VI/CoverageTest/CoverageTest.asm),
which displays a static32-bit coverage image. No image or implementation is
copied. Primary references are N64 Programming Manual
[30.1](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro30/30-01.htm),
[VI management](https://ultra64.ca/files/documentation/online-manuals/functions_reference_manual_2.0i/os/osVi.html),
and [SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables12,13,19,20. See the [qualification record](qualification/vi-output.md) and
[paired video/USB source samples for emulator developers](vi-output-samples.md).
