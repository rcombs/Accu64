# Combiner precision

Default rows 2630–2636 compare the RDP's fixed-point arithmetic against
independent integer references. Each draws a private eight-by-two window
using a nontextured, unshaded primitive. Only programmed primitive and
environment constants supply the first equation's inputs. This isolates
arithmetic from texture sampling, perspective and vertex interpolation.

| ID | Check | Arms |
|---|---|---:|
| 2630 | Fractional products and positive/negative rounding | 192 |
| 2631 | Final nine-bit expansion and saturation | 192 |
| 2632 | Intermediate RGB used as subtract-A | 192 |
| 2633 | Intermediate RGB used as subtract-B | 192 |
| 2634 | Intermediate RGB used as multiplier-C | 192 |
| 2635 | Intermediate RGB used as add-D | 192 |
| 2636 | Intermediate alpha used in a nontrivial RGB interpolation | 192 |

The equation is `(A-B)*C+D`. The integer reference expands A, B and D
using `E(x) = sign9(x-128)+128`, sign-extends C to nine bits, then computes
`floor(((E(A)-E(B))*sign9(C)+128)/256)+E(D)`. Final RGB is clamped to
0–255 after the same expansion. These rules distinguish rounding at the
product, eight-bit saturation between cycles, ordinary signed extension
and the different interpretation of a nine-bit multiplier.

For example, final intermediate values 383 and 384 become white and black,
respectively. Negative values -129 and -128 likewise become white and black.
A multiplier value 256 is negative after nine-bit sign extension. Rows
2632–2635 use each next-cycle slot to expose these differences; a decoder
cannot compensate for a renderer that clamps the first cycle early.

Row 2630 crosses sixteen coefficient values with twelve operand pairs,
including half-unit boundaries. Its addend is the second operand, making
it an in-range interpolation control. Other rows target thirty exact RGB
intermediates around -254, -129/-128, zero, 127/128, 255/256, 383/384 and
511, with independent colors in the other channels. They repeat the
boundary sets with varied second-stage coefficients and addends.

RGB subtract-B has no literal ONE input: selector six means key-center.
The RGB fixture uses environment, primitive and zero for this slot.
Literal ONE remains valid for RGB subtract-A and add-D. Alpha has its own
mux: subtract-B does support ONE, adding the -255 boundary to its thirty-one
reference intermediates. Row 2636 feeds the alpha result into
`(PRIM-ENV)*COMBINED_ALPHA+ENV`, exposing intermediate precision through RGB.
The host reference checks that an implementation which clamps alpha early
produces different final pixels. The framebuffer's coverage byte never
serves as an alpha oracle.

The [reference generator](../tools/generate_rdp_combiner_precision.py)
chooses exact scalar boundary inputs, then derives nonuniform RGB channels.
Host anchors check the expansion, signed multiplication, rounding and
counterexamples to early saturation. The ROM contains only the generated
answers and compares every resulting pixel. No runtime target arithmetic
is used to generate its own expected image.

Every arm scores seven completion/cursor/IRQ checks and all 128 framebuffer
words. The sixteen written pixels compare 24 RGB bits; the remaining
pixels and prefix/suffix guards compare all 32 bits. Setup, restoration and
the final arm count bring each row to 25,926 checks. Dither, blending, Z,
alpha comparison, keying and texture lookup are disabled. The fixed 30 ms
completion budget bounds recovery and is not a rendering performance band.
All state and packets use named scratch; the owning overlay holds the code
and constants. The [functional helper](../src/rdp/rdp_functional.h) restores
the original interrupt mask, DPC flags and CPU interrupt state.

`RAW 2630` through `RAW 2636` export `RCP1`: a 128-byte header followed by
192 samples of 1,192 bytes, totaling 228,992 bytes. Each sample retains
sixteen input/reference fields, ten I/O observations, sixteen expected
pixels, 128 actual framebuffer words and 128 command words. `raw0`, `raw1`
and `alpha0` in the metadata are **predicted intermediates**, not internal
hardware register readbacks. Their effects are tested by the selected
next-cycle input and final pixels. The
[decoder](../tools/check_rdp_precision.py) exposes this evidence and the ROM
verdict without adding a host-only pixel acceptance rule.

References: N64 Programming Manual
[12.6](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro12/12-06.htm)
(two-cycle combiner and sources), and
[SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
table 19 (separate RGB/alpha mux fields). The boundary behavior is qualified
on original hardware in the [console record](qualification/rdp-combiner-precision.md).
