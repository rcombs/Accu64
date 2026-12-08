/* Keep the measured donor, aliases and cache indices from sp-cache-refill. */
SECTIONS
{
    .refill_arena 0x8003c000 (NOLOAD) : { *(.refill_arena) }
}
INSERT BEFORE .bss;
