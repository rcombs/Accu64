#include "si_neutral_turn_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.99.si_neutral_turn,"a",@progbits
#define SNW_IMAGE_SYMBOL snw_image
#define SNW_END_SYMBOL snw_end
#define SNW_STORE_SYMBOL snw_store
#define SNW_READ_SYMBOL snw_read
#define SNW_STORE_VALUE $zero
#include "si_neutral_turn_program.inc"
