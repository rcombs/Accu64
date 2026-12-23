#include "resident_load_transfer_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.resident_load_transfer_image,"a",@progbits
    .balign 32
    .globl accu_rlt_image, accu_rlt_end, accu_rlt_body

    .macro tag op,base,offset,out
    cache   \op,\offset(\base)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\out($a0)
    .endm

accu_rlt_image:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    mfhi    $s2
    mflo    $s3
    mfc0    $s4,$28
    mfc0    $s5,$29

    li      $t0,RLT_CODE
    addiu   $t1,$t0,accu_rlt_end-accu_rlt_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    li      $s0,RLT_FRAME
    ld      $t0,RLT_FIRST64($s0)
    ld      $t1,RLT_SECOND64($s0)
    ld      $s1,RLT_INDEPENDENT($s0)
    ld      $v0,RLT_LOAD_SEED($s0)
    ld      $t4,RLT_HI_SEED($s0)
    ld      $t5,RLT_LO_SEED($s0)

    /* Witness both data lines and both branch paths. Index tag reads
       precede the TagLo seed. No CACHE instruction follows it until
       after the measured move and its readback. */
    li      $t1,RLT_CODE+RLT_BODY
    tag     0x04,$t1,0,RLT_TAGS
    tag     0x04,$t1,32,RLT_TAGS+4
    tag     0x05,$s0,0,RLT_TAGS+8
    tag     0x05,$s0,16,RLT_TAGS+12
    mthi    $t4
    nop
    nop
    mtlo    $t5
    mtc0    $zero,$28
    move    $a3,$a2
    move    $a2,$zero
    ori     $v1,$zero,RLT_ADDEND
    li      $t9,RLT_CODE
    addiu   $t9,$t9,.Lphase_branch-accu_rlt_image
    accu_count_phase_jump $a1

    .balign 32
    nop
    .rept 5
    nop
    .endr
.Lphase_branch:
    b       .Lopen
     nop

    .org accu_rlt_image+RLT_BODY-36
.Lopen:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9

    /* The load trades places with a NOP. The consumer remains at +8.
       Both conditional paths execute two jumps with NOP in the tested
       delay slot and a path marker in the join jump's delay slot. */
accu_rlt_body:
    nop
    nop
    nop
    nop
    b       .Lclose
     ori    $v1,$zero,1
    b       .Lclose
     ori    $v1,$zero,2

.Lclose:
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    mfc0    $t3,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t8,12($a0)
    sw      $t9,16($a0)
    sw      $t3,20($a0)
    sw      $v1,RLT_PATH($a0)
    sd      $v0,RLT_LOADED($a0)
    sd      $a2,RLT_VALUE($a0)

    mfhi    $t0
    mflo    $t1
    mfc0    $t2,$28
    sd      $t0,RLT_HI($a0)
    sd      $t1,RLT_LO($a0)
    sw      $t2,RLT_TAGLO($a0)
    sd      $s2,RLT_SAVED_HI($a0)
    sd      $s3,RLT_SAVED_LO($a0)
    sw      $s4,RLT_SAVED_TAGS($a0)
    sw      $s5,RLT_SAVED_TAGS+4($a0)

    mthi    $s2
    nop
    nop
    mtlo    $s3
    mtc0    $s4,$28
    mtc0    $s5,$29
    nop
    nop
    mfhi    $t0
    mflo    $t1
    mfc0    $t2,$28
    mfc0    $t3,$29
    sd      $t0,RLT_RESTORED_HI($a0)
    sd      $t1,RLT_RESTORED_LO($a0)
    sw      $t2,RLT_RESTORED_TAGS($a0)
    sw      $t3,RLT_RESTORED_TAGS+4($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
accu_rlt_end:
    .set pop
