SECTIONS
{
    .byte_data 0x80037480 (NOLOAD) : { *(.byte_data) }
    .byte_code 0x8003b000 (NOLOAD) : { *(.byte_code) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.byte_data) == 0x2040, "Unexpected byte-pair arena")
ASSERT(SIZEOF(.byte_code) == 160, "Unexpected byte-pair code aperture")
