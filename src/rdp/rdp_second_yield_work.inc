#include "../../tests/rdp_second_yield/producer.h"

    .section .rodata.rdp_second_yield,"a",@progbits
    .set noreorder
    .balign 8
    .globl producer, producer_end, audio_entry, audio_return, yield_first, yield_second, graphics_return

    .macro offer index
    lw      $9, END_ADDRESSES + 4 * \index($0)
    mtc0    $9, $9
    sw      $9, END_LOG + 4 * \index($0)
    .endm

    .macro work
1:
    addiu   $10, $10, -1
    bnez    $10, 1b
     nop
    .endm

producer:
    lw      $8, START_ADDRESS($0)
    mtc0    $8, $8
    sw      $8, START_LOG($0)
    offer   0
2:
    mfc0    $8, $4
    andi    $8, $8, 0x80
    beqz    $8, 2b
     nop
    ori     $8, $0, 0x1000
    mtc0    $8, $4
    break   0
yield_first:
    offer   1
    ori     $10, $0, 1024
    work
    lw      $8, WRAP_ADDRESS($0)
    beqz    $8, 3f
     nop
    mtc0    $8, $8
3:
    sw      $8, START_LOG + 4($0)
    offer   2
    lw      $10, POST_OFFER_ROUNDS($0)
    work
    mfc0    $8, $4
    andi    $8, $8, 0x80
    beqz    $8, 4f
     nop
    ori     $8, $0, 0x1000
    mtc0    $8, $4
    break   0
yield_second:
4:
    offer   3
    ori     $8, $0, 0x4000
    mtc0    $8, $4
    break   0
graphics_return:
    nop

    /* The audio slot uses its own register, preserving graphics state. */
audio_entry:
    lw      $16, AUDIO_ROUNDS($0)
5:
    addiu   $16, $16, -1
    bnez    $16, 5b
     nop
    break   0
audio_return:
    nop
producer_end:
