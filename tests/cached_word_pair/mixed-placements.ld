SECTIONS
{
    .pair_data 0x80027480 (NOLOAD) : { *(.pair_data) }
    .pair_code 0x8002A000 (NOLOAD) : { *(.pair_code) }
    .pair_pcm  0x80030000 (NOLOAD) : { *(.pair_pcm) }
}
INSERT BEFORE .bss;

ASSERT(SIZEOF(.pair_data) == 0x2040, "Unexpected mixed load-pair arena")
ASSERT(SIZEOF(.pair_code) == 128, "Unexpected mixed load-pair code")
ASSERT(SIZEOF(.pair_pcm) == 576, "Unexpected mixed load-pair PCM")
