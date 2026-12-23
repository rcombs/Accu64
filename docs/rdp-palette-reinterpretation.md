# Palette layout and tile-size reinterpretation

Default rows 2810–2812 compare palette contents loaded with LoadTLUT and
LoadBlock. LoadTLUT replicates a 16-bit entry across all four palette lanes;
a raw LoadBlock preserves four distinct halfwords per entry. Treating the
second layout as an ordinary array of replicated colors produces different
RGB and alpha values, especially with filtering.

Every row crosses RGBA tile sizes 4/8/16/32, both palette banks 0/1 for
4-bit indices, RGBA16/IA16 lookup interpretation, two source patterns, and
both upload methods. Each of 40 configurations draws separate RGB and
alpha-to-RGB arms, for 80 independently graded arms per result row:

- 2810 samples integer texture coordinates.
- 2811 samples quarter-texel S/T with neighboring-texel filtering.
- 2812 uses the same fractional coordinates with SAMPLE_TYPE disabled.
  This repeats one index across the four palette fetches and isolates
  interpolation between distinct palette lanes from neighboring indices.

The texture is uploaded through padded RGBA16 rows. Rendering reinterprets
the lower TMEM bank as RGBA4/8/16/32 with TLUT enabled. In the 16- and
32-bit render cases, the high byte of each lower-bank halfword supplies
the index; the test deliberately varies the ignored low byte. It does not
perform the ordinary split-bank RGBA32 upload. All indices are below 64,
and both palette paths initialize all four lanes of all 64 used entries.
All image pointers are 8-byte aligned; neighboring samples remain inside
the uploaded 16×2 texel extent.

The result row scores exact RGB and separately exposed alpha, untouched
pixels and guards, complete source/palette backing storage, DP completion,
cursor/interrupt assertion and acknowledgment, and ownership restoration.
No timing band is imposed. All live data uses named functional-RDP scratch
views, and the code and generated numeric references belong to the owning
test overlay. No new resident state or binary validator is required.

`RAW 2810` (or 2811/2812) exports RPR1 with the verdict, configuration,
expected channels, full framebuffer, source/palette data and guards, and
complete command list. Decode it with
`python3 tools/check_rdp_palette_reinterpretation.py capture.bin --check`.
These host diagnostics supplement the checks already scored in the ROM.

The independent numeric generator is
[`generate_rdp_palette_reinterpretation.py`](../tools/generate_rdp_palette_reinterpretation.py).
References: [Programming Manual13.9](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro13/13-09.html),
[14.3](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro14/14-03.html),
and [SGI Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables 6–10,19,21–22. The manual documents CI4/CI8 palettes;
RGBA16/32 reinterpretation and nonreplicated palettes deliberately probe
the hardware beyond that SDK contract. Palette addressing and three-point
interpolation were cross-checked against angrylion9c8b9ed3 and parallel-rdp
in ares1875ec6, then qualified on original hardware. The upstream coverage
source is [PeterLemon TEXRECT_Palette](https://github.com/PeterLemon/N64/blob/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RDP/TEXRECT_Palette/TEXRECT_Palette.asm).
All test input patterns and references are original; no upstream images or
implementation code are embedded.
