#include "../../tests/rdp_paint_tail/layout.h"

    .section .rodata
    .set noreorder
    .set noat
    .balign 8
    .globl producer, producer_end, write_start, after_break

    .macro observe out
    mfc0    $5,$8
    mfc0    $6,$9
    mfc0    $7,$10
    mfc0    $8,$11
    sw      $5,\out+0($0)
    sw      $6,\out+4($0)
    sw      $7,\out+8($0)
    sw      $8,\out+12($0)
    .endm

producer:
    lw      $1,IN_START($0)
    lw      $2,IN_END($0)
    observe OUT_BEFORE
    ori     $3,$0,0x400
    mtc0    $3,$4       /* SIG0 immediately before the offer. */
write_start:
    mtc0    $1,$8       /* Replaced by NOP for the monotone control. */
    observe OUT_START
    mtc0    $2,$9
    ori     $3,$0,0x1000
    mtc0    $3,$4       /* SIG1 after the END write. */
    observe OUT_END
    ori     $3,$0,OFFER_TAG
    sw      $3,OUT_TAG($0)
    break   0
after_break:
    nop
    .balign 8
producer_end:
