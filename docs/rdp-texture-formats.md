# Numeric texture formats and palettes

Default row 2600 draws original numeric textures into a private RGBA32
framebuffer and compares the pixels in the ROM. It covers the format families
demonstrated by [PeterLemon/N64 at 7085543e](https://github.com/PeterLemon/N64/tree/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RDP/32BPP/Rectangle/TextureRectangle),
using independently generated patterns and expected values.

| Native texture | Color interpretation | Alpha check |
| --- | --- | --- |
| RGBA16 | 5/5/5 bits expanded by replication | One bit expanded to 0/255 |
| RGBA32 | Separate full 8-bit channels, split TMEM banks | Full 8-bit value |
| I4 / I8 | Intensity replicated into RGB | The same intensity |
| IA4 / IA8 / IA16 | 3/4/8-bit intensity replicated into RGB | Separate 1/4/8-bit alpha |
| CI4 / CI8, RGBA16 TLUT | Independent palette RGBA values | Decoded palette alpha |
| CI4 / CI8, IA16 TLUT | Independent palette intensity | Decoded palette alpha |
| YUV16 | Deliberate exact YUV conversion | No native-alpha claim |

CI4 uses palette banks 0 and 5 with both lookup-table types. CI8 samples
boundary indices throughout the 256-entry table. Two source patterns cover
both rows, component boundaries, nibble ordering, odd TMEM row interleaving
and RGBA32's color/alpha bank split. Every native-alpha combination has a
second draw routing texture alpha into all three RGB channels. Thus all
advertised alpha bits are checked without depending on the framebuffer's
coverage storage. Fourteen format/palette combinations produce 54 arms.

The independent integer generator creates the encoded source bytes and
expected native RGBA values. Bit replication, palette decoding and input
packing have host reference anchors. YUV uses K0=K3=128 and K1=K2=K4=K5=0
with small signed chroma offsets, producing exact RGB:
R=Y+V-128, G=Y, B=Y+U-128. The selected inputs also agree with the filter's
rounded odd-coefficient arithmetic. Big-endian RDRAM words are U:Y0 and
V:Y1. The YUV source has 16 columns so the eight sampled columns have
complete chroma pairs without depending on the final odd-column clamp.
This checks packing and conversion, rather than a particular video colorspace.

The [N64 Programming Manual 12.4](https://ultra64.ca/files/documentation/online-manuals/man-v5-1/pro-man/pro12/12-04.htm)
describes texture types, loading and TLUTs; [12.5](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro12/12-05.html)
describes filtering/conversion. The
[SGI RDP Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
supplies command layouts and usage restrictions: pp. 3–11 for texture images,
tiles and loads, 25–29 for combine/other modes, and 37 for conversion.
RGBA32 and YUV use the split-bank row pitch. Sub-byte formats load padded
RGBA16 rows, then reinterpret them through the native render tile. TLUT
loading uses a 16-bit source image and 4-bit tile addressing to replicate
each entry into the four banks. These details are explicit in the fixture.

Each arm initializes commands, complete source/palette buffers and guards,
and a guarded 16×6 framebuffer. It programs all relevant tile, combine and
other-mode fields before drawing eight texels on each of two rows.
Perspective, dithering, blending, alpha comparison and Z testing are disabled.
The RGB filter path is selected explicitly; YUV selects conversion instead.
FullSync must finish the exact command range and publish MI.DP. A fixed
30 ms Count budget bounds the poll. Interrupt delivery is disabled while
the fixture owns completion. Cleanup acknowledges DP and restores its flags,
interrupt mask and CPU Status, with readback checks.

All 19,392 checks contribute to the console verdict: each sampled RGB value,
every other framebuffer/guard word, complete input/palette buffers,
completion/cursors, interrupt acknowledgement and restoration. The drawn
pixels' low framebuffer byte is retained observationally; native alpha is
scored through its separate RGB draw. Missing arms or timeout cannot pass.
This is functional coverage; per-command elapsed Count is diagnostic.

The static helper code stays in the owning overlay, and all live/retained
working data stays in named scratch. No library timing, call-graph or binary
code-shape checker determines acceptance.

Reproduce data with `python3 tools/generate_rdp_texture_formats.py --check`.
USB `RAW 2600` and the optical raw viewer export RTF1. Its 128-byte header
contains the semantic verdict and saved/restored state; each 2,056-byte arm
retains metadata, native references, completion observations, every framebuffer
word, source/palette guards and the complete command buffer. The full packet
is 111,152 bytes. Decode with
`python3 tools/check_rdp_texture_formats.py raw.bin --check`.
