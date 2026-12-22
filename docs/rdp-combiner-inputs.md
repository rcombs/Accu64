# Programmable combiner and key inputs

Default rows 2640–2649 check programmed combiner constants independently of
textures or vertex interpolation. Each arm draws a private, fully covered
window using nontextured, unshaded primitives. Exact integer references
supply the expected colors and key-alpha predicates; every result is scored
in the ROM.

| IDs | Inputs | Arms per row |
|---|---|---:|
| 2640 | All 256 primitive LOD fractions through RGB | 256 |
| 2641 | All 256 fractions through alpha, then a nonidentity RGB equation | 256 |
| 2642, 2643 | All 512 K4 encodings, lower/upper halves | 256 |
| 2644, 2645 | All 512 K5 encodings, lower/upper halves | 256 |
| 2646 | All 256 key-center values in each RGB component | 256 |
| 2647 | All 256 key-scale values in each RGB component | 256 |
| 2648 | Native key alpha: width boundaries and channel minimum | 150 |
| 2649 | Native key alpha: positive/negative halfway cases | 180 |

The primitive fraction comes from SetPrimColor, separately from its RGBA
value. Row 2640 uses `(PRIM-ENV)*PRIM_LOD_FRAC+ENV`. Row 2641 computes the
analogous alpha equation in cycle zero, then uses the intermediate alpha
in RGB interpolation. Per-pixel derivative LOD has its own
[texture-cycle rows](rdp-texture-cycles.md).

K4 enters subtract-B and therefore uses the special nine-bit A/B/D expansion;
K5 enters multiplier-C and uses signed nine-bit extension. Every raw encoding
is exercised, including the high bit. Both texture conversion stages remain
in RGB bypass mode. Key-center and key-scale rows use independent per-channel
permutations of a byte sweep with automatic keying disabled, isolating the
raw constant muxes. Each arm programs all key fields, including unused widths.
The arithmetic follows the [qualified precision rules](rdp-combiner-precision.md).

The native key rows enable chroma keying. Their RGB equation is
`(PRIM-KEYCENTER)*KEYSCALE`, and key mode sends the original subtract-A color
through the RGB bypass. Alpha fixup retains the product's fractional bits,
subtracts its magnitude from the programmed fractional width, and takes the
minimum across channels before saturating to eight bits. Positive halfway
residues receive the hardware's small magnitude adjustment. The numeric
reference preserves the full product through that operation.

Each key arm renders two adjacent four-by-two halves. The left half uses
alpha-compare threshold `expected_alpha`; the right uses the next threshold,
saturated at 255. The left must write. The right must remain unchanged unless
the expected alpha is 255. These adjacent comparisons bound the exact
observable eight-bit alpha; the framebuffer coverage byte is not used as an
alpha readback. A PipeSync drains the first primitive before SetBlendColor
changes the second threshold. Every arm therefore has a live-write control
as well as its upper-bound check.

Width cases cover all three limiting channels, positive and negative offsets,
and 25 boundary widths from zero through 4095. Host reference checks confirm
that each of the twelve width bits can change a scored write predicate.
The halfway matrix crosses five offsets, two scales, six widths and three
limiting channels. The reference's alpha values remain diagnostics; actual
acceptance comes from every pixel's in-ROM write/retain comparison.

Each arm scores seven completion/cursor/IRQ observations and all 128 frame
words. Written pixels compare all 24 RGB bits; rejected pixels and every
other pixel/guard compare all 32 bits. Setup, restoration and arm count add
six checks: 34,566 per byte-sweep row, 20,256 for width and 24,306 for halfway
cases. Waits use the existing fixed 30 ms recovery budget. These checks do
not assign rendering performance bands.

`RAW` exports `RCI1` version 2. A 128-byte header contains the semantic verdict
and ownership state. Each 872-byte sample retains sixteen reference fields,
ten device observations, 128 actual framebuffer words and 64 command words.
A scalar expected color avoids redundant copies of a constant sixteen-pixel
answer; the complete executed list fits the retained command capacity.
The maximum packet is 223,360 bytes. `draw_mask` uses bit zero for the left
half and bit one for the right. The
[decoder](../tools/check_rdp_inputs.py) also reads version 1 calibration
packets, normalizing their full-width write flag to the same mask.
[The generator](../tools/generate_rdp_combiner_inputs.py) and its fixtures
are original numeric references.

Primary references are the N64 Programming Manual
[12.6](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro12/12-06.htm)
and [15.5.4](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro15/15-05.htm),
and [SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables 19, 22 and 28–30. Fractional key fixup and RGB bypass were also
cross-checked against the
[pinned Angrylion reference](https://github.com/ata4/angrylion-rdp-plus/blob/9c8b9ed3e7d7f00dff8bc872ccdd3fba1a3673fc/src/core/n64video/rdp/combiner.c).
See the [original-console record](qualification/rdp-combiner-inputs.md).
