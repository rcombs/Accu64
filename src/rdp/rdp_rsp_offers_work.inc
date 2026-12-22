#include "../../tests/rdp_rsp_offers/producer.h"

    .section .rodata.rdp_rsp_producer,"a",@progbits
    .set noreorder
    .balign 8
    .globl producer_code, producer_code_end

    .macro offer index
    lw      $9, END_ADDRESSES + 4 * \index($0)
    mtc0    $9, $9
    sw      $9, OFFER_LOG + 4 * \index($0)
    .endm

    .macro work
    ori     $10, $0, DELAY_ROUNDS
1:
    addiu   $10, $10, -1
    bnez    $10, 1b
     addu   $11, $11, $10
    .endm

producer_code:
    move    $11, $0
    lw      $8, START_ADDRESS($0)
    mtc0    $8, $8
    offer   0
    work
    offer   1
    work

    /* The linear arm spends the corresponding slot on a local NOP. */
    lw      $8, WRAP_ADDRESS($0)
    beqz    $8, .Llinear
     nop
    b       .Llower
     mtc0   $8, $8
.Llinear:
    b       .Llower
     nop
.Llower:
    offer   2
    work
    offer   3
    work
    sw      $11, WORK_SUM($0)
    ori     $10, $0, FINISH_TAG
    sw      $10, WORK_DONE($0)
    break   0
    nop
producer_code_end:
