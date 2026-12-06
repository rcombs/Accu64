/* Keep the original command bytes and their RDRAM destinations. */
SECTIONS
{
    .fetch_arena 0x80023000 (NOLOAD) : { *(.fetch_arena) }
}
INSERT BEFORE .bss;
