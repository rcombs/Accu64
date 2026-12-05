/* The fixture has no heap users during measurement. Keep the static image
 * clear of the fixed scanout surface and generated instructions. */
ASSERT(__bss_end <= 0x80340000, "I-cache scanout fixture overlaps the scanout surface");
