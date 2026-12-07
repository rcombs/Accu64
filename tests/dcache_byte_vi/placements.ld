SECTIONS
{
    .byte_stream 0x8023fff0 (NOLOAD) : { KEEP(*(.byte_stream)) }
    .byte_scanout 0x80640000 (NOLOAD) : { KEEP(*(.byte_scanout)) }
}
INSERT AFTER .bss;
ASSERT(__bss_end <= ADDR(.byte_stream), "byte-stream fixture overlaps runtime BSS")
ASSERT(SIZEOF(.byte_stream) == 0x4020, "unexpected byte-stream geometry")
ASSERT(SIZEOF(.byte_scanout) == 0x25800, "unexpected scanout geometry")
