/* Fixed test-owned framebuffer and Expansion Pak instruction page. */
ASSERT(__bss_end <= 0x8038f900, "uncached fetch fixture overlaps its framebuffer")
