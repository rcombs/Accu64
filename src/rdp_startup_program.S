#include "rdp_startup.h"

/* The two arms differ in the RD_LEN issue slot and its BUSY wait.
 * The checksum reads the same three operands after the START write. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_startup_code
    .globl accu_rsp_startup_dma
    .globl accu_rsp_startup_end
accu_rsp_startup_code:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT + 4($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,RSP_STARTUP_BYTES - 1
    ori     $5,$0,RSP_STARTUP_INIT
1:  addiu   $5,$5,-1
    bne     $5,$0,1b
     nop
    mtc0    $3,$0
    mtc0    $2,$1
accu_rsp_startup_dma:
    mtc0    $4,$2
2:  mfc0    $5,$6
    bne     $5,$0,2b
     nop
    mtc0    $1,$8
    ori     $1,$0,RSP_STARTUP_INPUT + 8
    or      $6,$0,$0
    ori     $7,$0,RSP_STARTUP_OFFERS
3:  ori     $5,$0,RSP_STARTUP_WORK
    lw      $2,0($3)
4:  addiu   $5,$5,-1
    bne     $5,$0,4b
     addu   $6,$6,$2
    lw      $4,0($1)
    addiu   $1,$1,4
    mtc0    $4,$9
    addiu   $7,$7,-1
    bne     $7,$0,3b
     addiu  $3,$3,8
    sw      $6,RSP_STARTUP_SUM($0)
    break   0
    nop
accu_rsp_startup_end:
    .set pop
