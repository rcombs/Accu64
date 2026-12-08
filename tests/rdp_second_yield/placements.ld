/* Keep both test-owned surface sets at equal offsets in separate 2 MiB regions. */
SECTIONS
{
    .publish_low  0x80180000 (NOLOAD) : { *(.publish_low) }
    .publish_high 0x80380000 (NOLOAD) : { *(.publish_high) }
}
INSERT AFTER .bss;

ASSERT(SIZEOF(.publish_low) == SIZEOF(.publish_high), "Mismatched surface placement")
