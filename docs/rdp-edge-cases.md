# Extreme slopes, clipped FILL and antialiased edges

Rows 2912–2915 draw directly encoded edges to a guarded 16×6 RGBA32
target. The questions come from [Snapper64's triangle groups](https://github.com/HailToDodongo/snapper64/tree/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests).
The raw edge fields follow the SGI RDP Command Summary, table 12.
[WCK1](sp-ibist.md) records the list at field 32768, pixels at 32–127
and the neighboring words at 256–287. Every draw checks completion,
the cursor, interrupt acknowledgement and all output words.

* **2912** makes the lower minor edge active immediately. The left edge
  stays at x=2. The right edge starts at x=8 with 18 encodings including
  tiny fractions, signed extrema, integral crossings and high bits that
  disappear after wrapping. The top-left sample must lie inside the
  signed, wrapped span. In particular 08000000 alternates visible and
  empty lines, while 10000000 keeps the same extent on all six lines.
* **2913** uses FILL on twelve edge pairs including fractional endpoints,
  intersections and slopes extending outside the scissor. The checked-in
  16-bit masks for each scanline and the following row come from direct
  framebuffer readback. Bit x selects column x. The last two cases also write D1A57381 to the first
  two words of the next line. These words have explicit expected values.
  The remaining fourteen after them and all sixteen before the target
  stay guarded. The adjacent inward-clipped and vertical cases do not
  have that extension.
* **2914 and 2915** use the same twelve geometries in one-cycle mode.
  [Eight sample points](rdp-alpha-coverage.md) per pixel determine the
  mask. With image reads, full initial coverage and forced blending,
  CLAMP stores seven on every admitted pixel. WRAP stores the sample
  count minus one. Black source and an opaque input isolate the coverage
  byte from color interpolation. Pixels with zero samples retain the
  distinct initial color.

The references cover the listed commands. The FILL masks describe the
observed footprint and do not generalize the two-word extension to other
widths or edges.
