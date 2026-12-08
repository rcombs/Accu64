/* Keep command addresses and active observation storage fixed. The larger
   trace has its own space below the texture source and render surfaces. */
SECTIONS
{
    .origin_arena 0x80048000 (NOLOAD) : { *(.origin_arena) }
    .origin_observation 0x800D5C80 (NOLOAD) : { *(.origin_observation) }
    .origin_report 0x80100000 (NOLOAD) : { *(.origin_report) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.origin_arena) == 0x4b000, "Unexpected command arena extent")
ASSERT(SIZEOF(.origin_scan) == 320 * 240 * 2, "Unexpected reciprocal scanout size")
ASSERT(SIZEOF(.origin_texture) == 16, "Unexpected texture size")
ASSERT(__bss_end <= ADDR(.origin_texture), "Trace overlaps the texture source")
