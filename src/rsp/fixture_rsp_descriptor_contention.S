#include "rsp_descriptor_contention_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.108.sp_descriptors,"a",@progbits
    .balign 16
    .globl accu_descriptor_rsp, accu_descriptor_rsp_first, accu_descriptor_rsp_second
    .globl accu_descriptor_rsp_break, accu_descriptor_rsp_end
    .globl accu_descriptor_rsp_count, accu_descriptor_rsp_group, accu_descriptor_rsp_poll
    .globl accu_descriptor_rsp_poll_pad, accu_descriptor_rsp_log
accu_descriptor_rsp:
    lw      $1,SDC_RSP_ADDRESS($zero)
    lw      $2,SDC_RSP_STRIDE($zero)
    lw      $3,SDC_RSP_LOCAL($zero)
    lw      $4,SDC_RSP_LENGTH($zero)
accu_descriptor_rsp_count:
    ori     $7,$zero,SCA_GROUPS
    move    $8,$zero
    move    $9,$zero
.Lgroup:
accu_descriptor_rsp_group:
    .rept 8
    nop
    .endr
accu_descriptor_rsp_first:
    mtc0    $3,$0
    mtc0    $1,$1
    nop
    nop
    mtc0    $4,$3
accu_descriptor_rsp_poll:
1:  mfc0    $10,$6
    bnez    $10,1b
     nop
    addiu   $5,$3,SDC_HALF_BYTES
    addiu   $6,$1,SDC_HALF_BYTES
accu_descriptor_rsp_poll_pad:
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

    /* Install only in the trace visit. These replace NOP slots in the original image. */
accu_descriptor_rsp_log:
    move    $12,$zero
    sll     $13,$8,2
    addiu   $12,$12,1
    sw      $12,SDC_POLL_TRACE($13)

    /* Copy into the first wait slot for the queued and inert treatments. */
    .globl accu_descriptor_queue, accu_descriptor_queue_end
    .globl accu_descriptor_queue_offer, accu_descriptor_queue_full, accu_descriptor_queue_publish
accu_descriptor_queue:
    addiu   $5,$3,SDC_HALF_BYTES
    addiu   $6,$1,SDC_HALF_BYTES
    mtc0    $5,$0
    mtc0    $6,$1
accu_descriptor_queue_offer:
    mtc0    $4,$3
accu_descriptor_queue_full:
    mfc0    $13,$5
    nop
    addu    $9,$9,$13
accu_descriptor_queue_end:
accu_descriptor_queue_publish:
    sw      $9,SDC_RSP_FULL_COUNT($zero)
    .set pop
