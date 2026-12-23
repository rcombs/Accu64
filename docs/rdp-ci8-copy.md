# Eight-bit framebuffer COPY and internal palette

Default rows 2820–2823 copy CI8 textures through the TLUT into an 8-bit
color-index framebuffer. This is a memory-layout test; viewing those bytes
through a 16-bit VI image would add a separate reinterpretation step.

- 2820 crosses all eight byte alignments with widths 7/8/9.
- 2821 crosses the same alignments with widths 1/15/16/17.
- 2822 checks alpha-comparison thresholds 0/1/127.
- 2823 checks thresholds 128/254/255.

Both geometry rows use two patterns and disable alpha comparison. The
threshold rows cross two patterns, both TLUT interpretation bits, and
destination offsets 0/1/3/7. Each arm draws two rows, exercising the odd
texture-row word interchange as well as initial, complete and partial
destination bursts. Every palette entry and source texel is initialized;
all image pointers are 8-byte aligned.

With TLUT enabled, CI8 COPY writes the high byte of one palette entry
per source index. An eight-byte destination burst consumes eight source
indices at DSDX=4. The TLUT RGBA/IA interpretation bit does not decode or
transform the palette values in COPY. Threshold comparison independently
enables each output byte when that byte is at least the blend-alpha value.
Distinct high/low palette bytes and exact threshold boundaries distinguish
this from COPY16 packing and pairwise admission. Alpha dithering is disabled
so every expected byte is deterministic. The 32×2 source keeps all samples,
including the last partial burst, inside initialized texture data.

The ROM scores every byte of the full guarded frame, all source/palette
storage and guards, command completion/cursors and IRQ assertion/ack, and
RDP/CPU ownership restoration. Count supplies a fixed recovery budget,
with no timing band. Numeric footprints are generated independently by
[`generate_rdp_ci8_copy.py`](../tools/generate_rdp_ci8_copy.py).

`RAW 2820` (or 2821/2822/2823) exports RCI1: parameters, ROM verdict,
complete actual and expected frames, source/palette data with guards,
complete command list and device observations. Decode with
`python3 tools/check_rdp_ci8_copy.py capture.bin --check`.
An emulator can run and grade the same checks entirely in-ROM.

References: [Programming Manual14.6](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro14/14-06.html),
[13.11 alignment restrictions](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro13/13-11.html),
and [SGI Command Summary](https://ultra64.ca/files/documentation/silicon-graphics/SGI_RDP_Command_Summary.pdf)
tables 6–10,19,21–22. The initial predictor reused the COPY16 packing and paired-byte mask
found in emulator implementations. The original console disagreed: all48
initial geometry arms exactly match high-byte-per-index output instead.
The final independent model and every threshold are qualified on original
hardware. The failed prediction and raw captures are retained in the
qualification archive. Upstream
coverage source: [PeterLemon InternalPalette](https://github.com/PeterLemon/N64/blob/7085543e4a19d8c539fc9e0a4d2869e788b4ed4b/RDP/8BPP/Rectangle/TextureRectangle/TLUT/InternalPalette/InternalPalette.asm).
All palette values, texels and references are original. No physical capture
fixture or screenshot is needed for the scored memory checks.
