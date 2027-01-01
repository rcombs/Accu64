# Selecting SHADE without shade coefficients

Default row 2911 uses raw triangle commands (SGI RDP Command Summary,
Tri_NoShade and Tri_Shade). It follows the question raised by
[Snapper64's undefined shade cases](https://github.com/HailToDodongo/snapper64/blob/6ff43f57c25794b7ed6fa9a4c051191f699b0eaf/src/tests/RDPUndefShade1C.cpp).
The top two scanlines seed a known flat shade, then PipeSync separates
that draw from a second triangle. Both draws select SHADE in one-cycle
mode. The bottom triangle has either no coefficients or explicit
constant coefficients. The left edge moves from column 2 to 6, and
the right edge is vertical or slopes inward by two pixels per row.

With the coefficient block absent, neither seed color appears in the
second primitive. For this exact packet, number steps from one at
its left edge and add one on the second line. Red cycles through
128, 255, 0, 0. Green and blue equal 20 times the step. Explicit
coefficients instead yield RGB 60 90 C0 in hex. This is an empirical
reference for these command words and the following FullSync. Different
commands or padding could supply different values.

[WCK1](sp-ibist.md) fields 32–127 check both bands and every untouched
pixel. Fields 256–287 check the exterior guards and 32768 onward retain
the submitted command words. The low byte is stored coverage.
