/* Keep both test-owned surface sets at equal offsets in separate 2 MiB regions. */
SECTIONS
{
    .origin_texture 0x8017F000 (NOLOAD) : { *(.origin_texture) }
    .publish_low  0x80180000 (NOLOAD) : { *(.publish_low) }
    .origin_scan  0x8026D800 (NOLOAD) : { *(.origin_scan) }
    .publish_high 0x80380000 (NOLOAD) : { *(.publish_high) }
}
INSERT AFTER .bss;

ASSERT(SIZEOF(.publish_low) == SIZEOF(.publish_high), "Mismatched surface placement")
