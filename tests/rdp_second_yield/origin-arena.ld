/* Preserve the qualified command and lower scanout addresses. Keep the
   larger trace below libdragon's BSS end, clear of both scanout buffers. */
SECTIONS
{
    .origin_arena  0x80048000 (NOLOAD) : { *(.origin_arena) }
    .origin_report 0x80094000 (NOLOAD) : { *(.origin_report) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.origin_arena) == 0x4b000, "Unexpected command arena extent")
ASSERT(SIZEOF(.origin_scan) == 320 * 240 * 2, "Unexpected reciprocal scanout size")
