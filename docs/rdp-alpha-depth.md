# RGBA16 alpha, coverage and depth interactions

Default rows 2830–2837 test foreground admission with both Z comparison and
Z update enabled. They distinguish fragments that are discarded from those
that preserve color while still writing depth. All outputs are scored in
the ROM, including a separate witness for the hidden coverage bits.

| ID | AA | Forced blend | Blender second alpha factor |
|---|---:|---:|---|
| 2830 | 0 | 0 | Inverse pixel alpha |
| 2831 | 0 | 0 | Memory coverage |
| 2832 | 0 | 1 | Inverse pixel alpha |
| 2833 | 0 | 1 | Memory coverage |
| 2834 | 1 | 0 | Inverse pixel alpha |
| 2835 | 1 | 0 | Memory coverage |
| 2836 | 1 | 1 | Inverse pixel alpha |
| 2837 | 1 | 1 | Memory coverage |

Each row crosses all eight combinations of CVG_TIMES_ALPHA,
ALPHA_CVG_SELECT and COLOR_ON_CVG, both pixel/memory RGB second inputs,
and three texture-alpha cases: point-sampled 0, filtered 128 and
point-sampled 255. That gives 48 arms per row and 384 overall. Texture RGB
is red in all cases, isolating alpha interpolation from color interpolation.
All primitives cover a full pixel geometrically; alpha can reduce that
coverage before admission and storage.

Each arm performs two complete command submissions:

1. RDP FILL initializes the RGBA16 image to blue with stored coverage7
   and the depth image to `0xfffc`. Using FILL establishes hidden bits as
   well as visible words. A near foreground at primitive depth1024 draws
   four identical pixels. The ROM scores both full guarded images and
   source backing immediately after FullSync.
2. One duplicate pixel is destructively blended to gray using its memory
   coverage. This exposes all three stored coverage bits: coverage3 becomes
   `0x7bdf`, coverage7 becomes `0xffff`. Depth comparison/update are disabled
   only for this witness, and the depth image must remain unchanged. A
   farther green draw at depth2048 then targets a different duplicate.
   It must be occluded exactly when the foreground updated depth. The ROM
   scores both complete images and source storage again.

For example, AA off with zero alpha, coverage modulation and memory-color
selection can leave the original blue color while writing near depth. The
farther green draw must still fail. With AA on, zero modulated coverage
discards the fragment, leaving depth untouched so the green draw passes.
Checking only final RGB would conflate these paths in other render modes.

The reference uses exact five-bit forced-blend factors and RGBA16
quantization. Initial memory coverage7 and the strictly in-front foreground
make automatic blending bypass when FORCE_BLEND is off, so these tests
need no approximate-divider reference. The memory-alpha cases use equal
foreground/memory DZ encodings; the separate coverage witness programs
its disabled-Z shifter explicitly. RGB and alpha dithering are disabled.
Every arm independently checks color, depth, hidden-coverage witness,
untouched neighbors/guards, complete source backing, both completion/cursor
and IRQ paths, and RDP/CPU ownership restoration. Count only bounds recovery;
there is no timing band or statistical verdict.

`RAW 2830` (or any row through2837) exports RAD1: exact numeric predictions,
two actual color/depth/source snapshots, two complete command lists, device
observations, cleanup state and the ROM verdict. Semantic arm `2*n+phase`
identifies each arm's foreground or witness checkpoint. Decode with
`python3 tools/check_rdp_alpha_depth.py capture.bin --check`.

The original numeric generator is
[`generate_rdp_alpha_depth.py`](../tools/generate_rdp_alpha_depth.py).
References: [Programming Manual15.3](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro15/15-03.html),
[15.5](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro15/15-05.html),
and [SGI Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables 19–22. Alpha/coverage and memory-format predictions were cross-checked
against angrylion9c8b9ed3 and parallel-rdp in ares1875ec6, then qualified on
original hardware. Upstream coverage source:
[PeterLemon AlphaCoverage](https://github.com/PeterLemon/N64/blob/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RDP/AlphaCoverage/AlphaCoverage.asm).
Existing rows2650–2673 isolate coverage and blending in RGBA32 with Z
comparison/update disabled; this fixture adds their combined RGBA16 storage
and depth-admission behavior. No physical capture fixture is needed.
