#include "rdram_fixtures.h"

SECTIONS {
    /* Collect resident state first. The SDK heap starts at __bss_end,
     * immediately after the arena. The entire range is zeroed at boot. */
    .accu64_original_opaque ACCU_ORIGINAL_OPAQUE_BASE (NOLOAD) : {
        accu_original_opaque = .;
        . += ACCU_ORIGINAL_OPAQUE_BYTES;
    } :main
    .accu64_resident ALIGN(0x2000) (NOLOAD) : {
        *(.bss .bss.* .gnu.linkonce.b.* COMMON)
    } :main
    .accu64_scratch ACCU_SCRATCH_BASE (NOLOAD) : {
        accu_scratch = .;
        . += ACCU_SCRATCH_BYTES;
    } :main
    ASSERT(__bss_start <= accu_original_opaque,
           "The original opaque fixture must start within boot BSS")
    ASSERT(ADDR(.accu64_resident) + SIZEOF(.accu64_resident) <= ADDR(.accu64_scratch),
           "Accu64 resident state overlaps the shared scratch arena")
    ASSERT(__bss_start <= accu_scratch && accu_scratch + ACCU_SCRATCH_BYTES == __bss_end,
           "Accu64 scratch arena must be at the end of the boot BSS")
    ASSERT(__bss_end <= 0x80400000, "Accu64 scratch arena must fit inside base RDRAM")
}
INSERT BEFORE .bss;
