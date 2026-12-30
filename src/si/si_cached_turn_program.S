#include "si_neutral_turn_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_cached_turn,"a",@progbits

/* Same timed caller as SNW1. The second ABI argument holds the saved
   first PIF word until after the sole store slot. */
#define SNW_IMAGE_SYMBOL sct_image
#define SNW_END_SYMBOL sct_end
#define SNW_STORE_SYMBOL sct_store
#define SNW_READ_SYMBOL sct_read
#define SNW_STORE_VALUE $a1
#include "si_neutral_turn_program.inc"
