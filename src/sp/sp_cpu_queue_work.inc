#include "../../tests/sp_cpu_queue/layout.h"

    .section .rodata
    .set noreorder
    .set noat
    .balign 8
    .globl producer, producer_end, offer_mem, offer_dram, offer_len, after_break
#ifdef ACCU64_INCOMING_FULL
    .globl rewrite_mem, rewrite_dram, third_len
#endif

    .macro observe out
    mfc0    $12,$4
    mfc0    $13,$5
    mfc0    $14,$6
    mfc0    $15,$0
    mfc0    $16,$1
    mfc0    $17,$2
    mfc0    $18,$3
    sw      $12,\out+0($0)
    sw      $13,\out+4($0)
    sw      $14,\out+8($0)
    sw      $15,\out+12($0)
    sw      $16,\out+16($0)
    sw      $17,\out+20($0)
    sw      $18,\out+24($0)
    .endm

producer:
    lw      $1,IN_SOURCE($0)
    ori     $2,$0,DMEM_TARGET
    lui     $3,(NEXT_LEN >> 16)
    ori     $3,$3,(NEXT_LEN & 0xffff)
offer_mem:
    mtc0    $2,$0
offer_dram:
    mtc0    $1,$1
    observe OUT_BEFORE
offer_len:
    mtc0    $3,$2
    observe OUT_AFTER

#ifdef ACCU64_INCOMING_FULL
    lw      $5,IN_OTHER_SOURCE($0)
    ori     $6,$0,OTHER_TARGET
    ori     $7,$0,7
    /* The host replaces only these MTC0s for the matched controls. */
rewrite_mem:
    mtc0    $6,$0
rewrite_dram:
    mtc0    $5,$1
third_len:
    mtc0    $7,$2
    observe OUT_REWRITTEN
#endif
1:  mfc0    $9,$6
    bnez    $9,1b
     nop
    ori     $9,$0,DONE_TAG
    sw      $9,OUT_DONE($0)
    break   0
after_break:
    nop
    .balign 8
producer_end:
