#include "rdp_publication_cadence.h"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_timing.rdp_publication_cadence,"ax",@progbits
    .balign 32
    .globl accu_cadence_poll
    .globl accu_cadence_access
    .globl accu_cadence_poll_end
accu_cadence_poll:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    move    $a1,$a0
    li      $v0,CADENCE_CODE
    addiu   $v1,$v0,CADENCE_CODE_BYTES
1:  cache   0x14,0($v0)
    addiu   $v0,$v0,32
    bne     $v0,$v1,1b
     nop

    lw      $s0,0($a1)
    lw      $a0,4($a1)
    lw      $a2,8($a1)
    lw      $a3,12($a1)
    lw      $s2,16($a1)
    lw      $s1,20($a1)
    lui     $s3,0xa430
    lui     $s4,0xa410
    move    $s5,$zero                  /* Last nonterminal cursor tap */
    move    $s6,$zero                  /* First terminal cursor tap */
    move    $s7,$zero                  /* Last unchanged data tap */
    move    $t8,$zero                  /* First changed data tap */
    move    $t9,$zero                  /* Last raw MI.DP clear tap */
    move    $gp,$zero                  /* OR of data differences */
    move    $fp,$zero                  /* Actual first tap */
    move    $at,$zero                  /* Apertures sampled */
.Lwait:
    mfc0    $v0,$9
    subu    $v0,$v0,$s0
    subu    $v0,$v0,$a0
    bltz    $v0,.Lwait
     nop

    mfc0    $t0,$9
    subu    $t0,$t0,$s0
    lw      $t1,8($s3)
accu_cadence_access:
    lhu     $t2,0($a3)                /* Replaced by OR for the register sham */
    lw      $t3,8($s3)
    mfc0    $t4,$9
    subu    $t4,$t4,$s0
    lw      $t5,8($s4)
    mfc0    $t6,$9
    subu    $t6,$t6,$s0

    xor     $v1,$t2,$s2
    or      $gp,$gp,$v1
    bnez    $at,1f
     nop
    move    $fp,$t0
1:  addiu   $at,$at,1
    bnez    $t8,2f
     nop
    bnezl   $v1,2f
     move   $t8,$t4
    move    $s7,$t0
2:  bnez    $s6,3f
     xor    $v0,$t5,$s1
    beqzl   $v0,3f
     move   $s6,$t6
    move    $s5,$t4
3:  or      $v0,$t1,$t3
    andi    $v0,$v0,0x20
    bnez    $v0,.Ldone
     nop
    move    $t9,$t0
    addu    $a0,$a0,$a2
    li      $v0,CADENCE_LIMIT
    sltu    $v0,$a0,$v0
    bnez    $v0,.Lwait
     nop
.Ldone:
    sw      $fp,24($a1)
    sw      $at,28($a1)
    sw      $t0,32($a1)
    sw      $t4,36($a1)
    sw      $t2,40($a1)
    sw      $t1,44($a1)
    sw      $t3,48($a1)
    sw      $t5,52($a1)
    sw      $t6,56($a1)
    sw      $t9,60($a1)
    sw      $s5,64($a1)
    sw      $s6,68($a1)
    sw      $s7,72($a1)
    sw      $t8,76($a1)
    sw      $gp,80($a1)
    ld      $gp,72($sp)
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_cadence_poll+CADENCE_CODE_BYTES
accu_cadence_poll_end:
