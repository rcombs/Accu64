#include "rcp_mixed_posting_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl mpt_image, mpt_body, mpt_issue, mpt_read, mpt_end, mpt_stores, mpt_cause_ops
    .globl mpt_warm_limit, mpt_cause_sample, mpt_cause_end

    .macro mpt_stamp first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro mpt_tag at,offset
    li      $t9,MPT_CODE
    addiu   $t9,$t9,\at-mpt_image
    cache   0x04,0($t9)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,MPT_TAGS+\offset($s0)
    .endm

mpt_image:
    addiu   $sp,$sp,-56
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,48($sp)
    sw      $t1,52($sp)
    move    $s0,$a0
    lw      $s1,MPT_ADDRESS($s0)
    lw      $s2,MPT_ADDRESS+4($s0)
    lw      $s5,MPT_ADDRESS+8($s0)
    lw      $s3,MPT_VALUES($s0)
    lw      $s4,MPT_VALUES+4($s0)
    lw      $a3,MPT_PHASE($s0)
    li      $t0,MPT_CODE
mpt_warm_limit:
    addiu   $t1,$t0,mpt_end-mpt_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lui     $a1,0xa440
    lw      $t0,16($a1)
    sw      $t0,MPT_BEAM($s0)
    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
2:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,3f
     and    $t7,$t6,$t9
    bnez    $t7,4f
     nop
3:  subu    $t7,$t3,$t8
    bltz    $t7,2b
     move   $t5,$t6
    b       5f
     sw     $t6,MPT_RI+8($s0)
4:  sw      $t2,MPT_RI($s0)
    sw      $t3,MPT_RI+4($s0)
    sw      $t6,MPT_RI+8($s0)
5:  addiu   $t3,$t3,VWT_AGE
    sync
6:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,6b
     nop
    li      $t9,MPT_CODE
    addiu   $t9,$t9,.Lmpt_runway-mpt_image+20
    accu_count_phase_jump
.Lmpt_runway:
    .space 20,0
    b       .Lmpt_open
     nop

    .org mpt_image+MPT_OPEN_OFF
.Lmpt_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
mpt_body:
    /* Same consecutive slots for every route. The last SW precedes
       the issue close. The separate dependent LW observes CPU-visible
       uncached ordering (VR4300 UM §§4.9, 9.3), then SYNC closes. */
    .space  MPT_SLOTS*4,0
mpt_issue:
    mpt_stamp $t3,$t4,$t5
mpt_read:
    lw      $v0,0($s5)
    or      $v0,$v0,$zero
    mpt_stamp $t6,$t7,$t8
    sync
    mfc0    $t9,$9
    sw      $t0,MPT_STAMPS($s0)
    sw      $t1,MPT_STAMPS+4($s0)
    sw      $t2,MPT_STAMPS+8($s0)
    sw      $t3,MPT_STAMPS+12($s0)
    sw      $t4,MPT_STAMPS+16($s0)
    sw      $t5,MPT_STAMPS+20($s0)
    sw      $t6,MPT_STAMPS+24($s0)
    sw      $t7,MPT_STAMPS+28($s0)
    sw      $t8,MPT_STAMPS+32($s0)
    sw      $t9,MPT_STAMPS+36($s0)
    sw      $v0,MPT_READBACK($s0)
    lw      $t0,16($a2)
    sw      $t0,MPT_RI+12($s0)
    lw      $t0,16($a1)
    sw      $t0,MPT_BEAM+4($s0)
    mpt_tag .Lmpt_open,0
    mpt_tag mpt_body+60,4
    mpt_tag mpt_read,8
    lw      $t0,48($sp)
    lw      $t1,52($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ori     $t0,$zero,1
    sw      $t0,MPT_COMPLETE($s0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,56
    .balign 32,0
mpt_end:

mpt_stores:
    sw      $s3,0($s1)
    sw      $s4,0($s2)
mpt_cause_ops:
    sw      $s5,0($s1)           /* Final real MI_INTR_MASK command. */
    mfc0    $v0,$13              /* Observe IP2 without an ordered MMIO read. */
    .balign 32,0
    .space 18*4,0
mpt_cause_sample:
    mfc0    $v0,$13
    b       mpt_read+8
     or     $v0,$v0,$zero
    .balign 32,0
mpt_cause_end:
    .set pop
