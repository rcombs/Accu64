#include "rdp_startup.h"

    .section .rodata.accu64.after_timing.rdp_empty_startup,"a",@progbits
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_empty_startup_begin
    .globl accu_rsp_empty_startup_dma
    .globl accu_rsp_empty_startup_end
accu_rsp_empty_startup_begin:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $2,RSP_STARTUP_INPUT+4($0)
    ori     $3,$0,RSP_STARTUP_DATA
    ori     $4,$0,RSP_STARTUP_BYTES-1
    mtc0    $3,$0
    mtc0    $2,$1
accu_rsp_empty_startup_dma:
    mtc0    $4,$2
1:  mfc0    $5,$6
    bne     $5,$0,1b
     nop
    ori     $5,$0,256
2:  addiu   $5,$5,-1
    bne     $5,$0,2b
     nop
    mtc0    $1,$8
    mtc0    $1,$9
    ori     $5,$0,384             /* Keep the empty offer observable without a CPU handshake. */
3:  addiu   $5,$5,-1
    bne     $5,$0,3b
     nop
    addiu   $1,$1,8
    mtc0    $1,$9
    lw      $6,0($3)
    lw      $7,RSP_STARTUP_BYTES-4($3)
    xor     $6,$6,$7
    sw      $6,RSP_STARTUP_SUM($0)
    break   0
    nop
accu_rsp_empty_startup_end:
