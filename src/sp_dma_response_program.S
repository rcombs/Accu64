#include "sp_dma_response.h"
#include "dcache_index_rsp_layout.h"
#include "sru_refresh_poll.inc"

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

    .section .rodata.accu64.after_timing.sp_response_address,"a",@progbits
    .balign 16
    .globl sp_response_address,sp_response_address_early,sp_response_address_offer
    .globl sp_response_address_slots,sp_response_address_end
sp_response_address:
    lw      $8,0($zero)
    lw      $9,4($zero)
    ori     $10,$zero,RESPONSE_DESTINATION
    ori     $15,$zero,RESPONSE_SHAM_VALUE
    mtc0    $10,$0
sp_response_address_early:
    mtc0    $8,$1
    /* At delay 88, #1468 executes five setup slots and 88 three-slot
       loop iterations between its address write and its offer. */
    .rept RESPONSE_ADDRESS_GAP - 1
    nop
    .endr
    nop                         /* Adjacent arm moves the address write here. */
sp_response_address_offer:
    mtc0    $9,$2
sp_response_address_slots:
    .rept RESPONSE_MAX_GAP + 1
    nop
    .endr
    sw      $15,8($zero)
    break
     nop
sp_response_address_end:
    /* The spacing profile moves only the address write and the single tap. */
    .if sp_response_address_early - sp_response_address != 0x014 || \
        sp_response_address_offer - sp_response_address != 0x44c || \
        sp_response_address_slots - sp_response_address != 0x450 || \
        sp_response_address_end - sp_response_address - 4 != 0x55c
    .error "SP DMA spacing landmark moved"
    .endif

    .section .text.accu64.after_timing.sp_response_address_release,"ax",@progbits
    .balign 32
    .globl accu_sp_response_warm_release
    .ent accu_sp_response_warm_release
accu_sp_response_warm_release:
    /* Fill the release body before taking the Count or VI anchor. */
    la      $t0,accu_sp_response_release
    la      $t1,.Lrelease_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    jr      $ra
     sync
    .end accu_sp_response_warm_release

    .balign 32
    .globl accu_sp_response_release
    .ent accu_sp_response_release
accu_sp_response_release:
    /* a0 = release deadline, a1 = stamp. Hold both endpoints in
       registers until the RSP has stopped. */
    lui     $t0,0xa404
    ori     $t1,$zero,INDEX_RSP_RELEASE
    b       .Lrelease
     nop
    .balign 32
.Lrelease:
    mfc0    $t2,$9
    subu    $t3,$t2,$a0
    bltz    $t3,.Lrelease
     nop
    mfc0    $t4,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t5,$9
2:  mfc0    $t2,$9
    subu    $t3,$t2,$t5
    sltiu   $t3,$t3,RESPONSE_FINISH_WAIT
    bnez    $t3,2b
     nop
    sw      $t4,RESPONSE_ISSUE_LO($a1)
    jr      $ra
     sw     $t5,RESPONSE_ISSUE_HI($a1)
    .balign 32
.Lrelease_end:
    .end accu_sp_response_release

    .set push
    .set noreorder
    .section .text.accu64.after_scopes.final.16.sp_interlock_release,"ax",@progbits
    .balign 32
    .globl accu_sp_interlock_warm_release, accu_sp_interlock_release
    .ent accu_sp_interlock_warm_release
accu_sp_interlock_warm_release:
    la      $t0,accu_sp_interlock_release
    la      $t1,.Lisr_release_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    jr      $ra
     sync
    .end accu_sp_interlock_warm_release

    .balign 32
    .ent accu_sp_interlock_release
accu_sp_interlock_release:
    /* Same opening and HALT release as the original SBR1 worker.
       a2 enables the separate Cause.IP2 witness after release. */
    lui     $t0,0xa404
    ori     $t1,$zero,INDEX_RSP_RELEASE
    b       .Lisr_release
     nop
    .balign 32
.Lisr_release:
    mfc0    $t2,$9
    subu    $t3,$t2,$a0
    bltz    $t3,.Lisr_release
     nop
    mfc0    $t4,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t5,$9
    move    $t2,$zero
    move    $t3,$zero
    move    $v0,$zero
    move    $v1,$zero
    beqz    $a2,.Lisr_wait
     move   $t8,$zero
.Lisr_cause:
    mfc0    $v0,$9
    mfc0    $t8,$13
    mfc0    $v1,$9
    andi    $t9,$t8,0x400
    bnez    $t9,.Lisr_wait
     subu   $t9,$v1,$t5
    move    $t2,$v0
    sltiu   $t9,$t9,RESPONSE_FINISH_WAIT
    bnez    $t9,.Lisr_cause
     move   $t3,$v1
.Lisr_wait:
    mfc0    $t6,$9
    subu    $t6,$t6,$t5
    sltiu   $t6,$t6,RESPONSE_FINISH_WAIT
    bnez    $t6,.Lisr_wait
     nop
    sw      $t4,RESPONSE_ISSUE_LO($a1)
    sw      $t5,RESPONSE_ISSUE_HI($a1)
    sw      $v0,RESPONSE_READ_LO($a1)
    sw      $v1,RESPONSE_READ_HI($a1)
    sw      $t8,RESPONSE_VALUE($a1)
    sw      $t2,RESPONSE_STAMP_BYTES($a1)
    jr      $ra
     sw     $t3,RESPONSE_STAMP_BYTES+4($a1)
    .balign 32
.Lisr_release_end:
    .end accu_sp_interlock_release
    .set pop


    .section .rodata.sp_dma_response_release_image,"a",@progbits
    .balign 32
    .globl sp_response_release_image,sp_response_release_end
sp_response_release_image:
    li      $t0,RESPONSE_RSP_RELEASE_CODE
    addiu   $t1,$t0,RESPONSE_RSP_RELEASE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* a0 points at the uncached stamp. This is the only MMIO polling
       before release. No RI or SP polls run with the RSP active. */
    sru_refresh_poll
    beqz    $v1,.Lrsp_no_anchor
     addiu  $t8,$t7,RESPONSE_RELEASE_AGE
    lui     $t0,0xa404
    ori     $t1,$zero,INDEX_RSP_RELEASE
1:  mfc0    $t2,$9
    subu    $t3,$t2,$t8
    bltz    $t3,1b
     nop
    mfc0    $t4,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t5,$9
2:  mfc0    $t2,$9
    subu    $t3,$t2,$t5
    sltiu   $t3,$t3,RESPONSE_FINISH_WAIT
    bnez    $t3,2b
     nop
    sw      $t4,RESPONSE_ISSUE_LO($a0)
    sw      $t5,RESPONSE_ISSUE_HI($a0)
    sw      $v0,RESPONSE_READ_LO($a0)
    sw      $t7,RESPONSE_READ_HI($a0)
    jr      $ra
     ori    $v0,$zero,1
.Lrsp_no_anchor:
    jr      $ra
     move   $v0,$zero
    .org sp_response_release_image + RESPONSE_RSP_RELEASE_BYTES, 0
sp_response_release_end:
