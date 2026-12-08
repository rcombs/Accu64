/* The alternate surfaces retain their original offsets two MiB higher. */
SECTIONS
{
    .fetch_color_high 0x8022b800 (NOLOAD) : { *(.fetch_color_high) }
    .fetch_depth_high 0x8023c000 (NOLOAD) : { *(.fetch_depth_high) }
}
INSERT AFTER .bss;
ASSERT(SIZEOF(.fetch_color_high) == 0x10040, "Unexpected alternate color footprint")
ASSERT(SIZEOF(.fetch_depth_high) == 0x10040, "Unexpected alternate depth footprint")
