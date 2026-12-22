# Subpixel coverage, alpha and blending

Default rows 2650–2673 grade numeric rendering results on the console.
They use nontextured primitives in a guarded 16×6 RGBA32 framebuffer.
The original integer references retain both RGB and the stored coverage
bits; they never interpret the framebuffer coverage byte as alpha readback.

| IDs | Coverage | Arms per row |
|---|---|---:|
| 2650 | 102 subpixel geometries, AA on/off; zero-coverage store controls | 236 |
| 2651–2654 | CLAMP, WRAP, ZAP, SAVE × memory coverage × image read | 256 |
| 2655 | Automatic blend enable and nonblended coverage storage | 256 |
| 2656–2659 | AA on × alpha-times-coverage/coverage-select combinations | 224 |
| 2660–2663 | The same alpha paths with AA off | 224 |
| 2664 | Color-on-coverage, including overflow | 256 |
| 2665 | Every fog-alpha byte through the blender | 256 |
| 2666 | All P/M RGB mux pairs and selected factor boundaries | 192 |
| 2667 | Pixel, fog, shade and zero alpha sources | 192 |
| 2668–2669 | Memory-alpha factors at four primitive-DZ shift encodings | 256 |
| 2670 | Two-cycle intermediate RGB and final RGB muxes | 192 |
| 2671 | Every first-cycle alpha-compare value in two-cycle mode | 256 |
| 2672 | Nonforced normalization at exact power-of-two divisors | 192 |
| 2673 | Every one-cycle alpha-compare value | 256 |

The eight quarter-pixel samples are (0,0), (2,0), (1,1), (3,1),
(0,2), (2,2), (1,3), (3,3). Axis-aligned fractional rectangles and
two slants distinguish all attainable sample-count/top-left-bit pairs.
Every primitive is scissored to one pixel, including seven-sample slants
that otherwise extend into a neighbor. AA-on admission uses the modulated
sample count. AA-off admission uses the original top-left bit, even when
alpha modulation reduces the stored count to zero. The zero-count,
nonblended CLAMP controls exercise its coverage-minus-one wrap to seven.

References expand alpha 255 to 256 for coverage multiplication, preserve
rounding before coverage reduction, and independently model destination
coverage and effective memory coverage with image reads disabled. Black
RGB controls isolate these predicates from blender arithmetic. Alpha rows
render two separated pixels with thresholds equal to the expected alpha
and its saturated successor. The exact eight-bit comparison is observable
where coverage admits a write; rejected coverage is independently scored.
Two-cycle comparison uses first-cycle alpha while the final combiner alpha
is a different value, so the compared cycle is distinguishable.

Numeric blender cases expose five-bit factors, the extra unit on the
second factor, opaque pixel-alpha bypass, forced division, and all RGB
source selections. Constant shade alpha comes from a shaded primitive;
RGB remains programmed combiner constants. Memory-alpha cases disable Z
comparison/update and program primitive DZ explicitly to control the
shifters. Two-cycle memory RGB uses a uniform source plus a preceding
image read that seeds the memory-color latch without changing the source
word. PipeSync alone does not initialize that latch. The seed pixel and
every other untouched pixel remain part of the scored full-frame check.
Nonforced nonzero arithmetic is restricted to exact divisors 4, 8, 16 and
32. These cases do not claim arbitrary-divider or depth-buffer coverage.

Each arm scores seven cursor/completion/IRQ checks and all 128 framebuffer
words, including prefix/suffix guards, rejected pixels and coverage bits.
Setup, restoration and arm count add six checks: `135 × arms + 6` per row.
The fixed 30 ms device timeout is recovery, not a performance band. Every
arm must pass. All live state and buffers use named scratch; constants and
static helper routines belong to the two owning test overlays.

`RAW` exports RAC1 version 1: a 128-byte header containing the semantic
verdict and ownership state, followed by 872-byte samples. Each sample
contains sixteen expanded reference fields, ten device observations,
128 actual framebuffer words and the complete command list padded to
64 words. The maximum packet is 223,360 bytes. Source vectors use compact
44-byte records; [the generator](../tools/generate_rdp_alpha_coverage.py)
and [decoder](../tools/check_rdp_alpha.py) document both representations.

Primary references are the N64 Programming Manual
[15.2](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro15/15-02.htm),
[15.3](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro15/15-03.htm),
[15.5](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro15/15-05.htm),
and [SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables 12, 13, 19 and 20. Functional coverage/blender behavior was also
cross-checked against the
[pinned Angrylion reference](https://github.com/ata4/angrylion-rdp-plus/tree/9c8b9ed3e7d7f00dff8bc872ccdd3fba1a3673fc/src/core/n64video/rdp).
No upstream implementation code is copied. See the
[original-console record](qualification/rdp-alpha-coverage.md).
