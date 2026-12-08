#define ACCU64_INDEX_RSP
#define index_order_work accu_dcache_index_rsp_work
#include "dcache_index_order_work.inc"

    .section .rodata.index_rsp,"a",@progbits
    .balign 8
    .globl index_rsp_program, index_rsp_offer, index_rsp_program_end
index_rsp_program:
    /* The issued/drained signal protocol mirrors the CPU-to-RSP refill probe.
       One short descriptor samples a single tagged qword. */
    lw      $8,0($0)
    lw      $9,4($0)
    ori     $10,$0,INDEX_RSP_LOCAL
    mtc0    $10,$0
    mtc0    $8,$1
    ori     $11,$0,7
    ori     $12,$0,0x400
    ori     $13,$0,0x1000
    beqz    $9,2f
     move   $14,$0
1:
    addiu   $9,$9,-1
    bnez    $9,1b
     nop
2:
index_rsp_offer:
    mtc0    $11,$2
    mtc0    $12,$4
    mfc0    $15,$6
    mfc0    $8,$1
    mfc0    $9,$2
    sw      $15,8($0)
    sw      $8,12($0)
    sw      $9,16($0)
3:
    beqz    $15,4f
     nop
    addiu   $14,$14,1
    mfc0    $15,$6
    b       3b
     nop
4:
    mtc0    $13,$4
    mfc0    $8,$0
    mfc0    $9,$1
    mfc0    $10,$2
    sw      $14,20($0)
    sw      $8,24($0)
    sw      $9,28($0)
    sw      $10,32($0)
    break   0
index_rsp_program_end:
