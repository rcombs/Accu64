#include "rsp_descriptor_contention_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.108.sp_descriptors,"a",@progbits
    .balign 16
    .globl accu_descriptor_rsp, accu_descriptor_rsp_first, accu_descriptor_rsp_second
    .globl accu_descriptor_rsp_break, accu_descriptor_rsp_end
accu_descriptor_rsp:
    lw      $1,SDC_RSP_ADDRESS($zero)
    lw      $2,SDC_RSP_STRIDE($zero)
    lw      $3,SDC_RSP_LOCAL($zero)
    lw      $4,SDC_RSP_LENGTH($zero)
    ori     $7,$zero,SCA_GROUPS
    move    $8,$zero
    move    $9,$zero
.Lgroup:
    .rept 8
    nop
    .endr
accu_descriptor_rsp_first:
    mtc0    $3,$0
    mtc0    $1,$1
    nop
    nop
    mtc0    $4,$3
1:  mfc0    $10,$6
    bnez    $10,1b
     nop
    addiu   $5,$3,SDC_HALF_BYTES
    addiu   $6,$1,SDC_HALF_BYTES
    .rept 8
    nop
    .endr
accu_descriptor_rsp_second:
    mtc0    $5,$0
    mtc0    $6,$1
    nop
    nop
    mtc0    $4,$3
1:  mfc0    $10,$6
    bnez    $10,1b
     nop
    lw      $11,SCA_RSP_READ_LOCAL($zero)
    addiu   $8,$8,1
    addu    $9,$9,$11
    bne     $8,$7,.Lgroup
     addu   $1,$1,$2
    sw      $8,SCA_RSP_DONE($zero)
    sw      $9,SCA_RSP_SUM($zero)
accu_descriptor_rsp_break:
    break   0
accu_descriptor_rsp_end:
    .set pop
