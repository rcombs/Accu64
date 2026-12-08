SECTIONS
{
    .pair_data 0x80027480 (NOLOAD) : { *(.pair_data) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.pair_data) == 64, "Unexpected cached word-pair arena")
