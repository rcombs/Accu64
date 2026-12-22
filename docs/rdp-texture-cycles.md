# Texture cycles, mip selection and LOD

These Default rows turn texture-cycle and mipmap examples into exact
console-visible checks. They use the private framebuffer and bounded device
ownership from [texture formats](rdp-texture-formats.md). The original numeric
IA16 images identify all eight tiles with independent intensity and alpha
tags. No screenshot or emulator output supplies the expected results.

| ID | Check | Arms |
|---|---|---:|
| 2620 | Raw one/two-cycle texture mux routing | 144 |
| 2621, 2622 | Ordinary mip selection, intensity and alpha | 144 each |
| 2623, 2624 | Sharpen mip selection, intensity and alpha | 144 each |
| 2625, 2626 | Detail mip selection, intensity and alpha | 144 each |
| 2627 | Signed LOD fraction and minimum-level clamp | 171 |
| 2628 | Spatial current/next-pixel texture routing | 48 |
| 2629 | LOD fraction at the maximum-level limit | 48 |

Row 2620 samples all primitive tile numbers, including the tile-seven wrap,
with two source patterns and independent intensity/alpha observations.
It compares cycle-zero TEX0 and TEX1 followed by COMBINED pass-through,
and direct raw texture inputs in cycle one. One-cycle controls use primitive
tiles zero and seven. Raw mux fields avoid the SDK's logical texture-name
remapping. Alpha travels through RGB, so framebuffer coverage cannot hide
its eight source bits.

Rows 2621–2626 cross every maximum mip level with derivatives of
`0.5,1.5,3,6,12,24,48,96,128` texels per pixel. Both texture fetches are
observed separately, and the derivative alternates between X and Y. Mip and
fraction primitives traverse toward increasing X, matching the reference
derivative sign. The spatial pipeline primitive uses the opposite direction.
Primitive tile numbers rotate through all eight descriptors. These cases
cover magnification, every mip index, coarse-level clamping and descriptor
wrap. Detail selects the extra high-resolution tile; sharpen preserves
its two finest samples during magnification where ordinary mipmapping
collapses them. Simultaneous detail and sharpen are outside this contract.

Row 2627 observes the fraction with nonzero primitive and environment RGB
constants: `ENV + round(PRIM * signed_fraction / 256)`. The constants keep
all channels within range, including negative sharpen fractions. The row
crosses 25 positive, zero and negative gradients with minimum levels zero
and 31, then adds seven boundary gradients with minimum 17, in all three
modes. The negative-gradient magnitude complements the difference without
adding one; `-32` therefore lies below the one-texel boundary. Row 2629
crosses maximum levels zero through three with four derivatives in each
mode to check fraction behavior when tile selection reaches its limit.

Row 2628 replaces the uniform tile tags with a nonlinear spatial pattern.
The primitive traverses right to left: the raw pipelined input samples the
next pixel in that direction. Separate one-row primitives end at the scissor bottom, preventing
a following scanline from supplying a different initial coordinate.
Every pixel distinguishes the selected current/next-coordinate pattern.
This fixture checks those values, without claiming general multi-row
scanline-transition rules.
The source image precompensates LoadTile's odd-row word exchange because
each render descriptor starts at its tagged row and samples relative T=0.

A raw textured triangle supplies the maximum-level field absent from
texture rectangles. Its vertical edges span X=0..16 and Y=1..5; the scissor
selects the fully covered interior X=4..12, Y=2..4. Spatial arms instead
use two one-row primitives ending at the respective scissor bottoms. Perspective, filtering,
dither, alpha compare, Z and forced blending are disabled. Spatial cases
wrap S at eight texels; uniform tags clamp S and T so large derivatives
cannot escape into another tile. All eight descriptors and all input
bytes are replaced for each arm.

Every arm scores seven completion/cursor/IRQ checks, 128 framebuffer words
and 64 source words. Drawn pixels compare all RGB bits; the framebuffer
coverage byte is retained as an observation. All words outside the draw
and the complete source guards compare exactly. Setup, four restoration
checks and the final arm count add six checks per row. Thus 144-arm rows
have 28,662 checks, the 171-arm row 34,035 and 48-arm rows 9,558.
No arm may be discarded. The fixed 30 ms device wait bounds recovery;
these rows do not assign performance bands to rendering.

`RAW` exports `RCY1`: a 128-byte header with ROM verdict and ownership state,
then 1,448 bytes per arm. Each sample retains sixteen reference fields,
ten device observations, sixteen expected colors, 128 framebuffer words,
64 source words and 128 command words. The largest packet is 247,736 bytes.
[`tools/check_rdp_cycles.py`](../tools/check_rdp_cycles.py) decodes the
numeric evidence and existing ROM verdict. The independent generator is
[`tools/generate_rdp_cycles.py`](../tools/generate_rdp_cycles.py).

Primary references are the N64 Programming Manual
[13.7](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro13/13-07.htm)
(tile selection, detail and sharpen),
[12.6](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro12/12-06.htm)
(combiner) and the
[SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
(edge/texture coefficients and raw mux fields). Coverage motivation comes
from [PeterLemon/N64's texture examples](https://github.com/PeterLemon/N64/tree/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RDP).

See [original-console qualification](qualification/rdp-texture-cycles.md).
