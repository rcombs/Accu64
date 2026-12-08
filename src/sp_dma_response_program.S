#include "sp_dma_response.h"

    .set noreorder
    .section .rodata.sp_dma_response,"a",@progbits
    .balign 16
    .globl sp_response_rsp,sp_response_rsp_offer,sp_response_rsp_slots,sp_response_rsp_end
sp_response_rsp:
    lw      $8,0($zero)
    lw      $9,4($zero)
    ori     $10,$zero,RESPONSE_DESTINATION
    ori     $15,$zero,RESPONSE_SHAM_VALUE
    mtc0    $10,$0
    mtc0    $8,$1
sp_response_rsp_offer:
    mtc0    $9,$2
sp_response_rsp_slots:
    /* Patch one slot per fresh visit. The offer and BREAK stay at fixed PCs. */
    .rept RESPONSE_MAX_GAP + 1
    nop
    .endr
    sw      $15,8($zero)
    break
     nop
sp_response_rsp_end:

    .section .text.accu_sp_dma_response_cpu,"ax",@progbits
    .balign 32
    .globl accu_sp_dma_response_cpu
    .ent accu_sp_dma_response_cpu
accu_sp_dma_response_cpu:
    /* a0 = RD_LEN, a1 = sample register or zero, a2 = gap, a3 = stamp. */
    la      $t0,.Lcpu_offer
    la      $t1,.Lcpu_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t1,0xa404
    la      $t9,.Lcpu_read
    sll     $a2,$a2,2
    subu    $t9,$t9,$a2
    ori     $t4,$zero,RESPONSE_SHAM_VALUE
    b       .Lcpu_offer
     nop

    /* Keep the cache-fill loop and the timed body in distinct lines of
       this contiguous 288-byte image. Reject growth past either boundary. */
    .org accu_sp_dma_response_cpu + 0x60, 0
.Lcpu_offer:
    mfc0    $t0,$9
    sw      $a0,8($t1)
    mfc0    $t5,$9
    jr      $t9
     nop
    .rept 32
    nop
    .endr
.Lcpu_read:
    mfc0    $t2,$9
    bnezl   $a1,2f
     lw     $t4,0($a1)
2:  mfc0    $t3,$9
    sw      $t0,RESPONSE_ISSUE_LO($a3)
    sw      $t5,RESPONSE_ISSUE_HI($a3)
    sw      $t2,RESPONSE_READ_LO($a3)
    sw      $t3,RESPONSE_READ_HI($a3)
    jr      $ra
     sw     $t4,RESPONSE_VALUE($a3)
    .org accu_sp_dma_response_cpu + 0x120, 0
.Lcpu_end:
    .end accu_sp_dma_response_cpu
