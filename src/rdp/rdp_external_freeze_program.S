#include "rdp_external_freeze_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rdp_external_freeze_image,"a",@progbits
    .balign 32
    .globl accu_external_freeze_sampler
accu_external_freeze_sampler:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    lui     $s1,0xa410
    lui     $s5,0xa430
    bal     1f
     addiu  $s5,$s5,8
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lw      $s2,FEP_FIRST($s0)
    lw      $s3,FEP_THIRD($s0)
    lw      $s4,FEP_FOURTH($s0)
    lw      $a1,FEP_START($s0)
    lw      $a2,FEP_END($s0)
    lw      $a3,FEP_GATE_TARGET($s0)
    lw      $t4,FEP_SINK($s0)
    li      $t5,FEP_STORE_WORD
    li      $t6,8

    .macro at_target
1:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,1b
     nop
    bal     .Lsample
     addiu  $s6,$s6,FEP_SAMPLE_BYTES
    .endm

    .macro at_age age
    addiu   $t0,$s7,\age
    at_target
    .endm

    .balign 32
.Lhot:
    mfc0    $t0,$9
    sw      $a1,0($s1)
    sync
    mfc0    $t1,$9
    sw      $a2,4($s1)
    sync
    mfc0    $t2,$9
    sw      $t0,FEP_OFFER($s0)
    sw      $t1,FEP_OFFER+4($s0)
    sw      $t2,FEP_OFFER+8($s0)
    li      $t8,FEP_GATE_TIMEOUT
    addu    $t8,$t8,$t2
.Lgate:
    mfc0    $t0,$9
    lw      $t1,8($s1)
    mfc0    $t2,$9
    sltu    $t3,$t1,$a3
    beqz    $t3,.Lready
     subu   $t3,$t2,$t8
    bltz    $t3,.Lgate
     nop
    b       .Lreturn
     li     $v0,1
.Lready:
    lw      $t3,12($s1)
    mfc0    $t7,$9
    sw      $t0,FEP_GATE($s0)
    sw      $t1,FEP_GATE+4($s0)
    sw      $t2,FEP_GATE+8($s0)
    sw      $t3,FEP_GATE+12($s0)
    sw      $t7,FEP_GATE+16($s0)
    /* All timed variants use this PC and the same Count/SYNC sequence.
       Only the three optional stores and the FREEZE write are patched. */
    b       .Lprelude
     nop

    .org accu_external_freeze_sampler+FEP_PRE_WRITES-4
.Lprelude:
    mfc0    $a2,$9
    sw      $t5,0($t4)
    sw      $t5,16($t4)
    sw      $t5,32($t4)
    mfc0    $a3,$9
    /* RSP Programmer's Guide, Tables 4-4 and 4-5, FREEZE and DMA_BUSY. */
    sw      $t6,12($s1)
    mfc0    $v0,$9
    sync
    mfc0    $v1,$9
    move    $s7,$v1
    bal     .Lsample
     addiu  $s6,$s0,FEP_SAMPLES

    sw      $a2,FEP_FREEZE($s0)
    sw      $a3,FEP_FREEZE+4($s0)
    sw      $v0,FEP_FREEZE+8($s0)
    sw      $v1,FEP_FREEZE+12($s0)
    /* With posted writes the first five-read snapshot can occupy the
       +64 slot. Preserve the +150 cut and separate the next observation. */
    lw      $t0,FEP_POSTED_PLAN($s0)
    li      $a1,64
    beqz    $t0,1f
     li     $a2,150
    li      $a1,150
    li      $a2,256
1:  addu    $t0,$s7,$a1
    at_target
    addu    $t0,$s7,$a2
    at_target
    at_age  500
    at_age  2048

    li      $t6,4
    b       .Lthaw
     nop
    .org accu_external_freeze_sampler+FEP_THAW_WRITE-4
.Lthaw:
    mfc0    $a2,$9
    sw      $t6,12($s1)
    mfc0    $a3,$9
    sync
    mfc0    $v1,$9
    move    $s7,$v1
    bal     .Lsample
     addiu  $s6,$s6,FEP_SAMPLE_BYTES
    sw      $a2,FEP_THAW($s0)
    sw      $a3,FEP_THAW+4($s0)
    sw      $v1,FEP_THAW+8($s0)
    at_age  128
    b       .Lreturn
     move   $v0,$zero

    .balign 32
.Lsample:
    /* Capture the five replies and all six timestamp boundaries before
       publishing any data. STATUS always follows the selected first read. */
    mfc0    $t0,$9
    lw      $t1,0($s2)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    lw      $t3,12($s1)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    lw      $t5,0($s3)
    or      $t5,$t5,$zero
    mfc0    $t6,$9
    lw      $t7,0($s4)
    or      $t7,$t7,$zero
    mfc0    $t8,$9
    lw      $t9,0($s5)
    or      $t9,$t9,$zero
    mfc0    $a0,$9
    sw      $t0,0($s6)
    sw      $t1,4($s6)
    sw      $t2,8($s6)
    sw      $t3,12($s6)
    sw      $t4,16($s6)
    sw      $t5,20($s6)
    sw      $t6,24($s6)
    sw      $t7,28($s6)
    sw      $t8,32($s6)
    sw      $t9,36($s6)
    jr      $ra
     sw     $a0,40($s6)

.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80

    /* The single-cut profiles branch here instead of taking the first
       snapshot. s3 is the cut age and s4 selects the thaw endpoint. */
    .globl accu_external_freeze_cut
accu_external_freeze_cut:
    sw      $a2,FEP_FREEZE($s0)
    sw      $a3,FEP_FREEZE+4($s0)
    sw      $v0,FEP_FREEZE+8($s0)
    sw      $v1,FEP_FREEZE+12($s0)
    bnez    $s4,.Lcut_thaw
     nop
    bal     .Lone_current
     addu   $t0,$s7,$s3
.Lcut_thaw:
    addiu   $t0,$s7,2304
3:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,3b
     nop
    ori     $t6,$zero,4
    mfc0    $a2,$9
    sw      $t6,12($s1)
    mfc0    $a3,$9
    sync
    mfc0    $v1,$9
    beqz    $s4,.Lcut_done
     addu   $t0,$v1,$s3
    bal     .Lone_current
     nop
.Lcut_done:
    sw      $a2,FEP_THAW($s0)
    sw      $a3,FEP_THAW+4($s0)
    sw      $v1,FEP_THAW+8($s0)
    b       .Lreturn
     move   $v0,$zero
.Lone_current:
4:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,4b
     nop
    mfc0    $t0,$9
    lw      $t1,8($s1)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,0($s6)
    sw      $t1,4($s6)
    jr      $ra
     sw     $t2,8($s6)
    .balign 32
.Lend:
    .org accu_external_freeze_sampler+FEP_CODE_BYTES
    .set pop
