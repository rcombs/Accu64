#include "mi_reciprocal_layout.h"

    .section .rodata.accu64.mi_reciprocal, "a", @progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_mrp_image, accu_mrp_end, accu_mrp_offer, accu_mrp_read
accu_mrp_image:
    /* No stack or memory access outside the warmed lines after this setup,
       except RI before launch and the selected MMIO operation. */
    move    $t0,$a1
    addiu   $t1,$a1,accu_mrp_end-accu_mrp_image
1:  cache   0x14,0($t0)         /* Fill I-cache line. */
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,MRP_LIVE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    lw      $a2,MRP_TARGET($a0)
    lw      $a3,MRP_OFFER($a0)
    lw      $t0,MRP_VALUE($a0)
    lw      $t1,MRP_START_RSP($a0)
    lw      $t2,MRP_PHASE($a0)
    lw      $a1,MRP_COUNT($a0)
    sync

    /* Catch a rising RI bank indication before offering the work. Keep
       both ends of its aperture and avoid RI reads during the workload. */
    lui     $v0,0xa470
    mfc0    $t5,$9
    move    $t6,$zero
1:  mfc0    $t4,$9
    lw      $t8,16($v0)        /* RI_REFRESH at 0xa4700010. */
    srl     $t9,$t8,16
    andi    $t9,$t9,3
    xori    $at,$t9,2
    bnez    $at,2f
     xori   $at,$t9,3
    move    $t7,$t4
    b       3f
     li     $t6,1
2:  bnez    $at,3f
     nop
    bnez    $t6,4f
     nop
3:  mfc0    $t4,$9
    subu    $t4,$t4,$t5
    sltiu   $at,$t4,MRP_TIMEOUT
    bnez    $at,1b
     nop
    jr      $ra
     nop

4:  mfc0    $t4,$9
    sw      $t7,MRP_EDGE_LO($a0)
    sw      $t4,MRP_EDGE_HI($a0)
    sw      $t8,MRP_RI($a0)
    addu    $t2,$t4,$t2
1:  mfc0    $t4,$9
    subu    $t4,$t4,$t2
    bltz    $t4,1b
     nop
    mfc0    $t5,$9
accu_mrp_offer:
    sw      $t0,0($a3)         /* NOP in the separately parked visit. */
    mfc0    $t4,$9
    beqz    $t1,1f
     sw     $t5,MRP_OFFER_LO($a0)
    sw      $t1,8($a3)         /* SP_STATUS after SP_RD_LEN starts DMA. */
1:  sw      $t4,MRP_OFFER_HI($a0)
    addiu   $t3,$t5,MRP_FIRST
    addiu   $t6,$a0,MRP_SAMPLE
    move    $t9,$zero

    /* Count is half-rate (VR4300 User's Manual §6.3.3). Absolute
       deadlines avoid accumulating a slip in subsequent openings.
       The read and dependent use stay at fixed PCs in every visit. */
1:  mfc0    $t7,$9
    subu    $t2,$t7,$t3
    bltz    $t2,1b
     nop
    mfc0    $t7,$9
accu_mrp_read:
    lw      $t9,0($a2)         /* NOP in the Cause-only sham. */
    or      $t9,$t9,$zero
    mfc0    $t8,$9
    mfc0    $v0,$9
    mfc0    $v1,$13
    mfc0    $t0,$9
    sw      $t7,0($t6)
    sw      $t8,4($t6)
    sw      $t9,8($t6)
    sw      $v0,12($t6)
    sw      $t0,16($t6)
    sw      $v1,20($t6)
    addiu   $t6,$t6,MRP_SAMPLE_BYTES
    addiu   $a1,$a1,-1
    bnez    $a1,1b
     addiu  $t3,$t3,MRP_PERIOD

    /* If IP2 rose after the train, bracket it with Count/Cause only. The
       caller also checks the earlier brackets in the retained samples. */
    lw      $t1,MRP_PARKED($a0)
    bnez    $t1,4f
     lw     $t8,12-MRP_SAMPLE_BYTES($t6)
1:  mfc0    $v0,$9
    mfc0    $v1,$13
    mfc0    $t0,$9
    andi    $t2,$v1,MRP_IP2
    bnez    $t2,3f
     subu   $t2,$t0,$t5
    sltiu   $at,$t2,MRP_TIMEOUT
    bnez    $at,1b
     move   $t8,$v0
3:  sw      $t8,MRP_CLEAR($a0)
    sw      $t0,MRP_SET($a0)
    sw      $v1,MRP_CAUSE($a0)
4:  jr      $ra
     nop
    .balign 32
accu_mrp_end:

    .balign 8
    .globl accu_mrp_rsp, accu_mrp_rsp_save, accu_mrp_rsp_restore, accu_mrp_rsp_end
accu_mrp_rsp:
    /* RSP COP0 c6 is SP_DMA_BUSY (RSP Programmer's Guide §4.3).
       The observer only fetches IMEM and reads its local control port. */
1:  mfc0    $t0,$6
    bnez    $t0,1b
     nop
    break   0
    nop
accu_mrp_rsp_save:
    sw      $t0,0xfc0($zero)
    break   0
    nop
accu_mrp_rsp_restore:
    lw      $t0,0xfc0($zero)
    break   0
    nop
accu_mrp_rsp_end:
