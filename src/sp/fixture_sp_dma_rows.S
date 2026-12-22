#define producer accu_sp_dma_rows_producer
#define producer_end accu_sp_dma_rows_producer_end
#define offer_mem accu_sp_dma_rows_offer_mem
#define offer_dram accu_sp_dma_rows_offer_dram
#define offer_len accu_sp_dma_rows_offer_len
#define after_break accu_sp_dma_rows_after_break
#include "../../tests/sp_dma_rows/layout.h"

    .section .rodata
    .set noreorder
    .set noat
    .balign 8
    .globl producer, producer_end, offer_mem, offer_dram, offer_len, after_break

    .macro observe out
    mfc0    $12,$4
    mfc0    $13,$0
    mfc0    $14,$1
    mfc0    $15,$2
    mfc0    $16,$3
    sw      $12,\out+0($0)
    sw      $13,\out+4($0)
    sw      $14,\out+8($0)
    sw      $15,\out+12($0)
    sw      $16,\out+16($0)
    .endm

producer:
    lw      $1,IN_PRIMARY($0)
    lw      $2,IN_LENGTH($0)
    lw      $3,IN_DESTINATION($0)
    ori     $4,$0,0x1000
    mtc0    $4,$0
    mtc0    $1,$1
    mtc0    $2,$2

    /* Wait for the primary to leave the admission slot in both arms. */
1:  mfc0    $9,$4
    andi    $9,$9,8
    bnez    $9,1b
     nop
offer_mem:
    mtc0    $0,$0
offer_dram:
    mtc0    $3,$1
    observe OUT_BEFORE
offer_len:
    mtc0    $0,$3
    observe OUT_AFTER

    or      $10,$0,$0
2:  mfc0    $9,$6
    bnez    $9,2b
     addiu  $10,$10,1
    sw      $10,OUT_POLLS($0)
    ori     $9,$0,DONE_TAG
    sw      $9,OUT_DONE($0)
    break   0
after_break:
    nop
    .balign 8
producer_end:
