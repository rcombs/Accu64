#include "rsp_dma_row.h"

/* Same local and RDRAM addresses on every iteration. The CPU patches the
 * single RD_LEN write to NOP for the matched no-DMA control. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_row_begin
    .globl accu_rsp_row_offer
    .globl accu_rsp_row_end
accu_rsp_row_begin:
    lw      $1,RSP_ROW_INPUT($0)
    lw      $2,RSP_ROW_INPUT + 4($0)
    lw      $3,RSP_ROW_INPUT + 8($0)
    lw      $4,RSP_ROW_INPUT + 12($0)
    or      $6,$0,$0
    or      $7,$0,$0
1:  mtc0    $1,$0
    mtc0    $2,$1
accu_rsp_row_offer:
    mtc0    $3,$2
2:  mfc0    $5,$6
    bne     $5,$0,2b
     addu   $6,$6,$5
    addiu   $4,$4,-1
    bne     $4,$0,1b
     addiu  $7,$7,1
    sw      $6,RSP_ROW_RESULT($0)
    sw      $7,RSP_ROW_RESULT + 4($0)
    break   0
accu_rsp_row_end:
    .set pop
