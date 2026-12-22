#include "rdp/rdp_startup.h"

    .section .rodata

/* Offer a primary and at most one successor. The scalar tail leaves a
 * quiet gap between DMA drain and the independent BREAK witness. */
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_dmem_roll_begin
    .globl accu_dmem_roll_first
    .globl accu_dmem_roll_second
    .globl accu_dmem_roll_end
accu_dmem_roll_begin:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT + 4($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,2047
    mtc0    $3,$0
    mtc0    $1,$1
accu_dmem_roll_first:
    mtc0    $4,$2
    ori     $4,$0,RSP_STARTUP_BYTES - 1
    mtc0    $3,$0
    mtc0    $2,$1
accu_dmem_roll_second:
    mtc0    $4,$2
1:  mfc0    $5,$6
    bne     $5,$0,1b
     nop
    ori     $4,$0,2048
2:  addiu   $4,$4,-1
    bne     $4,$0,2b
     nop
    break   0
accu_dmem_roll_end:
    .set pop
