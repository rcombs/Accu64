SECTIONS
{
    .copy_sources 0x80060000 (NOLOAD) : { *(.copy_sources) }
    .copy_target  0x80070400 (NOLOAD) : { *(.copy_target) }
    .copy_victims 0x80080000 (NOLOAD) : { *(.copy_victims) }
    .copy_scanout 0x80118000 (NOLOAD) : { *(.copy_scanout) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.copy_sources) == 0x1900, "Unexpected copy source arena")
ASSERT(SIZEOF(.copy_target)  == 0x900, "Unexpected copy destination arena")
ASSERT(SIZEOF(.copy_victims) == 0x1900, "Unexpected copy victim arena")
ASSERT(SIZEOF(.copy_scanout) == 320 * 240 * 2, "Unexpected scanout extent")
