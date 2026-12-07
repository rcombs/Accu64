/* Fixed test-owned framebuffer and Expansion Pak instruction page. */
ASSERT(__bss_end <= 0x8038fa80, "uncached fetch fixture overlaps its framebuffer")
