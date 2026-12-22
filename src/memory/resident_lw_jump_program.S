#include "resident_lw_jump_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.resident_lw_jump_image,"a",@progbits
    .balign 32
    .globl accu_rlj_image, accu_rlj_end, accu_rlj_body, accu_rlj_close, accu_rlj_decoy
accu_rlj_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)

    li      $t0,RLJ_CODE
    addiu   $t1,$t0,accu_rlj_end-accu_rlj_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    li      $s4,RLJ_FRAME
    lw      $t0,0($s4)
    lw      $t0,16($s4)
    li      $s0,RLJ_CODE+RLJ_BODY+RLJ_TARGET
    addiu   $s1,$s0,RLJ_STEP
    addiu   $s2,$s1,RLJ_STEP
    addiu   $s3,$s2,RLJ_STEP
    move    $s5,$zero
    move    $s6,$zero
    li      $v0,RLJ_CODE
    addiu   $v0,$v0,accu_rlj_decoy-accu_rlj_image
    move    $v1,$v0
    move    $a2,$v0
    /* a3 is the goal for the shared runway. The four link seeds and
       the fourth load seed after it occupy six clocks including a NOP. */
    move    $a3,$a1
    li      $t9,RLJ_CODE
    addiu   $t9,$t9,.Lrunway-accu_rlj_image+20
    accu_count_phase_jump

.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org accu_rlj_image+RLJ_BODY-60
.Lopen:
    move    $a3,$v0
    addiu   $t4,$zero,-1
    addiu   $t5,$zero,-1
    addiu   $t6,$zero,-1
    addiu   $t7,$zero,-1
    nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9

    .macro hop bit
    nop                         /* Early LW/SW or NOP. */
    nop                         /* Late LW/SW, independent ALU or NOP. */
    b       accu_rlj_decoy      /* Replaced by the measured transfer. */
     nop                        /* Common jump delay slot. */
    b       accu_rlj_decoy      /* Bounded wrong-path exit. */
     nop
    nop
    ori     $s5,$s5,\bit        /* One distinct witness per warm target. */
    .endm

accu_rlj_body:
    hop     1
    hop     2
    hop     4
    hop     8
    b       accu_rlj_close
     nop
accu_rlj_decoy:
    b       accu_rlj_close
     ori    $s5,$s5,0x8000

accu_rlj_close:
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
    sw      $v0,RLJ_LOADS($a0)
    sw      $v1,RLJ_LOADS+4($a0)
    sw      $a2,RLJ_LOADS+8($a0)
    sw      $a3,RLJ_LOADS+12($a0)
    sw      $t4,RLJ_LINKS($a0)
    sw      $t5,RLJ_LINKS+4($a0)
    sw      $t6,RLJ_LINKS+8($a0)
    sw      $t7,RLJ_LINKS+12($a0)
    sw      $s5,RLJ_VISITED($a0)
    sw      $s6,RLJ_ALU($a0)
    lw      $t0,16($s4)
    sw      $t0,RLJ_STORED($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
accu_rlj_end:
    .set pop
