#include "rdp_deferred_thaw_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_scopes.final.61.deferred_thaw_poll,"ax",@progbits
    .balign 32
    .globl accu_deferred_thaw_poll
    .ent accu_deferred_thaw_poll
accu_deferred_thaw_poll:
    li      $t0,THAW_PC
    addiu   $t1,$t0,THAW_IMAGE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    lw      $t0,THAW_START_REG($a0)
    lw      $t1,THAW_END_REG($a0)
    lw      $t2,THAW_VALUE($a0)
    lw      $a1,THAW_READ_REG($a0)
    lw      $a2,THAW_AGE($a0)
    lw      $a3,THAW_POLL($a0)
    lw      $t8,THAW_PIXEL($a0)
    lui     $t9,0xa410
    lui     $v1,0xa430
    lw      $t7,THAW_START_VALUE($a0)
    mfc0    $t3,$9
    sw      $t7,0($t0)
    sync
    mfc0    $t4,$9
    mfc0    $t5,$9
    sw      $t2,0($t1)
    sync
    mfc0    $t6,$9

    /* Check the reservation while frozen, with the same traffic on
       both paths. Leave time for all output stores to settle before
       the thaw gate. The cut itself stays entirely in registers. */
    sw      $t3,THAW_START_LO($a0)
    sw      $t4,THAW_START_HI($a0)
    sw      $t5,THAW_OFFER_LO($a0)
    sw      $t6,THAW_OFFER_HI($a0)
    mfc0    $t2,$9
    lw      $t3,8($t9)
    lw      $t4,12($t9)
    lw      $t5,4($t9)
    lw      $t7,8($v1)
    lw      $t8,0($t8)
    mfc0    $v0,$9
    sw      $t2,THAW_FROZEN_LO($a0)
    sw      $t3,THAW_FROZEN_CURRENT($a0)
    sw      $t4,THAW_FROZEN_STATUS($a0)
    sw      $t5,THAW_FROZEN_END($a0)
    sw      $t7,THAW_FROZEN_MI($a0)
    sw      $t8,THAW_FROZEN_PIXEL($a0)
    sw      $v0,THAW_FROZEN_HI($a0)
    sync
    addiu   $t6,$t6,THAW_AFTER_OFFER
    li      $t0,4
2:  mfc0    $t1,$9
    subu    $t1,$t1,$t6
    bltz    $t1,2b
     nop
    mfc0    $t2,$9
    sw      $t0,12($t9)
    sync
    mfc0    $t3,$9
    addu    $t6,$t3,$a2
    move    $v0,$zero
    move    $v1,$zero
3:  mfc0    $t1,$9
    subu    $t1,$t1,$t6
    bltz    $t1,3b
     nop
4:  mfc0    $t4,$9
    lw      $t5,0($a1)
    or      $t5,$t5,$zero
    mfc0    $t7,$9
    beqz    $a3,5f
     andi   $t8,$t5,0x20
    bnez    $t8,5f
     subu   $t8,$t7,$t3
    move    $v0,$t4
    move    $v1,$t5
    sltiu   $t8,$t8,THAW_LIMIT
    bnez    $t8,4b
     nop
5:  sw      $t2,THAW_RELEASE_LO($a0)
    sw      $t3,THAW_RELEASE_HI($a0)
    sw      $t4,THAW_READ_LO($a0)
    sw      $t7,THAW_READ_HI($a0)
    sw      $t5,THAW_READ_VALUE($a0)
    sw      $v0,THAW_NEGATIVE_LO($a0)
    jr      $ra
     sw     $v1,THAW_NEGATIVE_VALUE($a0)
    .org accu_deferred_thaw_poll + THAW_IMAGE_BYTES
    .end accu_deferred_thaw_poll
