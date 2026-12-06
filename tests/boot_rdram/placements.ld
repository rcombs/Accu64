SECTIONS {}
ASSERT(__bss_end <= 0x80181000, "Application overlaps the first observed RDRAM page");
