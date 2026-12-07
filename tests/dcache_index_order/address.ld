SECTIONS
{
    PROVIDE(index_second_bank = 0x8037e000);
    .index_low 0x8017e000 (NOLOAD) : { *(.index_low) }
    .index_high index_second_bank (NOLOAD) : { *(.index_high) }
}
INSERT AFTER .bss;
