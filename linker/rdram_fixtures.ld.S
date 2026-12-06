#include "rdram_fixtures.h"

SECTIONS {
    /* The fixed arena keeps its physical address. Retained traces follow
     * it in boot-zeroed RAM, before the SDK heap at __bss_end. */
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
    .accu64_traces ALIGN(64) (NOLOAD) : {
        *(.accu64_trace)
    } :main
    ASSERT(__bss_start <= accu_original_opaque,
           "The original opaque fixture must start within boot BSS")
    ASSERT(ADDR(.accu64_resident) + SIZEOF(.accu64_resident) <= ADDR(.accu64_scratch),
           "Accu64 resident state overlaps the shared scratch arena")
    ASSERT(__bss_start <= accu_scratch && __bss_end <= 0x80000000 + ACCU_EXPANSION_CPU_PAGE,
           "Accu64 BSS must end below the fixed CPU read fixture")
}
INSERT BEFORE .bss;
