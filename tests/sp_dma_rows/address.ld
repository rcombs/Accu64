/* Retain the address-rewrite cartridge's DMA addresses. */
SECTIONS {
    .sp_dma_arena 0x80021000 (NOLOAD) : { KEEP(*(.sp_dma_arena)) }
}
INSERT BEFORE .bss;
ASSERT(SIZEOF(.sp_dma_arena) == 0x1800, "wrong SP DMA arena extent");
