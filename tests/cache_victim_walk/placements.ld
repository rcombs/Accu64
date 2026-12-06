/* Preserve the physical addresses from the qualified one-loop cartridge. */
SECTIONS
{
    .walk_scan  0x80026800 (NOLOAD) : { *(.walk_scan) }
    .walk_pcm   0x8004C000 (NOLOAD) : { *(.walk_pcm) }
    .walk_arena 0x80050000 (NOLOAD) : { *(.walk_arena) }
    .walk_code  0x80058000 (NOLOAD) : { *(.walk_code) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.walk_scan) == 153600, "unexpected scanout allocation")
ASSERT(SIZEOF(.walk_pcm) == 640, "unexpected PCM allocation")
ASSERT(SIZEOF(.walk_arena) == 32768, "unexpected walker allocation")
ASSERT(SIZEOF(.walk_code) == 1024, "unexpected code allocation")
