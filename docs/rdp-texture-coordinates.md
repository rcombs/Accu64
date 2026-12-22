# Texture coordinates and filtering

Default rows 2610 (`rdp.texture.coordinates`), 2611
(`rdp.texture.filters`) and 2612 (`rdp.texture.filter-edges`) check rendered RGB values against fixed integer
references. They extend the texture examples in PeterLemon/N64 into
self-scoring console tests. They use the same bounded ownership and private
framebuffer fixture as [texture formats](rdp-texture-formats.md).

Row 2610 has 177 arms: every S/T mask combination from one to three bits,
independent mirroring, negative and upper-boundary starts, explicit clamping
with fractional tile origins, point samples around fractional boundaries,
and all sixteen shift fields on each axis. Zero mask forces clamping.
The shift cases include arithmetic right shifts, signed left-shift wrap,
and negative coordinates. Each arm draws eight by two pixels from one of
two nonlinear eight-by-eight RGBA16 patterns.

Row 2611 has 162 arms: every pair of fractions from
`0,1,7,8,15,16,17,24,31`, with both three-point filtering and midpoint
averaging enabled. This crosses both interpolation triangles and includes
wrapped neighbor taps. At the exact half-texel center, midpoint mode averages
all four taps; elsewhere it uses the same three-point interpolation.

Row 2612 adds 144 filtered boundary arms: negative and upper-edge starts
with independent S/T mirroring and one-to-three-bit masks, and both implicit
and explicit clamping at integral and fractional tile origins. Both filter
modes run every boundary setup.

The independent [reference generator](../tools/generate_rdp_coordinates.py)
applies the operations in integer fixed point, expands RGBA16 channels,
and emits the expected sixteen colors for every arm. Host anchor tests
include the manual's clamp/mirror sequence and hand-computed interpolation
planes. The reference texture is an original numeric pattern, rather than
an upstream screenshot or emulator capture.

The ROM scores 24 RGB bits at every drawn pixel, full words everywhere
outside the rectangle, and the complete source buffer including its guards.
The framebuffer's low byte is retained as coverage information; these rows
do not assert its value. DPC start/end/current, completion, IRQ assertion and
acknowledgement, and restoration are scored too. Row 2610 has 35,229 checks;
row 2611 has 32,244; row 2612 has 28,662. All arms must pass. A fixed 30 ms device wait bounds
recovery and is not a performance band. Every arm replaces the complete
source tile, mode, descriptor, scissor, combiner and private framebuffer.
Interrupt state, MI mask and DPC flags are restored before returning.

`RAW 2610`, `RAW 2611` and `RAW 2612` export `RCO1` packets. Their 128-byte header includes
the semantic verdict and ownership state; each 1,464-byte sample retains
the twenty reference fields, ten I/O observations, sixteen expected colors,
128 framebuffer words, 64 source words and 128 command words. The decoder
[`tools/check_rdp_coordinates.py`](../tools/check_rdp_coordinates.py) exposes
the ROM verdict and numeric observations. It does not add a host-only pixel
acceptance rule. Complete packets are 259,256, 237,296 and 210,944 bytes.

References:

- [N64 Programming Manual 13.4](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro13/13-04.htm): tile coordinate transformations.
- [12.5](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-05.html) and [14.1](https://ultra64.ca/files/documentation/online-manuals/man-v5-2/allman52/pro-man/pro14/14-01.htm): texture sampling and filtering.
- [SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf): tile, rectangle and mode command fields.
- [PeterLemon/N64](https://github.com/PeterLemon/N64/tree/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RDP): upstream coverage motivation.

See the [scoped qualification record](qualification/rdp-texture-coordinates.md).
