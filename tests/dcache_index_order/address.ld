SECTIONS
{
    .index_low 0x8017e000 (NOLOAD) : { *(.index_low) }
    .index_high 0x8037e000 (NOLOAD) : { *(.index_high) }
}
INSERT AFTER .bss;
