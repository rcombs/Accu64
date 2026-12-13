#include "rdp_owner_fifo.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.5.rdp_owner_fifo_program,"a",@progbits
    .balign 32
    .globl accu_owner_fifo_program, accu_owner_fifo_before, accu_owner_fifo_end_write
    .globl accu_owner_fifo_first_current, accu_owner_fifo_program_end
accu_owner_fifo_program:
    /* a0 is the result, a1 old END, a2 lower START, a3 an optional deadline. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    lui     $t8,0xa410
    lui     $t9,0xa430
    mfc0    $t0,$9
    addiu   $v0,$zero,0x1800
    sll     $v0,$v0,8
    addu    $v0,$v0,$t0
    bnez    $a3,.Lgate
     move   $s0,$zero

    .balign 32
.Lterminal:
    mfc0    $t0,$9
    lw      $t1,8($t8)
    mfc0    $v1,$9
    beq     $t1,$a1,.Loffer
     move   $s1,$v1
    subu    $t2,$t0,$v0
    bltz    $t2,.Lterminal
     move   $s0,$t0
    b       .Lreturn
     nop

.Lgate:
    mfc0    $t0,$9
    subu    $v1,$t0,$a3
    bltz    $v1,.Lgate
     move   $s1,$zero

.Loffer:
    addiu   $a1,$a2,FIFO_SUCCESSOR_BYTES
    .balign 32
accu_owner_fifo_before:
    mfc0    $s2,$9
    lw      $s3,8($t8)
    lw      $s4,12($t8)
    lw      $s5,8($t9)
    mfc0    $s6,$9
    sw      $a2,0($t8)
accu_owner_fifo_end_write:
    sw      $a1,4($t8)
    sync
    mfc0    $s7,$9
accu_owner_fifo_first_current:
    lw      $t1,8($t8)
    mfc0    $t2,$9
    lw      $t3,12($t8)
    lw      $t4,8($t9)
    mfc0    $t5,$9

    /* A positive first sample may have advanced during the END write. */
    move    $t6,$s6
    move    $t7,$t2
    subu    $v0,$t1,$a2
    addiu   $v0,$v0,-1
    sltiu   $v0,$v0,FIFO_SUCCESSOR_BYTES
    bnez    $v0,.Lstore
     move   $v1,$t1
    addiu   $a3,$s7,FIFO_EARLY_LIMIT
    move    $t6,$s7
    .balign 32
.Ladvance:
    mfc0    $t0,$9
    lw      $v1,8($t8)
    mfc0    $t7,$9
    subu    $v0,$v1,$a2
    addiu   $v0,$v0,-1
    sltiu   $v0,$v0,FIFO_SUCCESSOR_BYTES
    bnez    $v0,.Lstore
     subu   $v0,$t7,$a3
    bltz    $v0,.Ladvance
     move   $t6,$t0
    move    $t7,$zero
.Lstore:
    sw      $s0,FIFO_OLD_LAST($a0)
    sw      $s1,FIFO_OLD_FIRST($a0)
    sw      $s2,FIFO_BEFORE_LO($a0)
    sw      $s6,FIFO_BEFORE_HI($a0)
    sw      $s3,FIFO_BEFORE_CURRENT($a0)
    sw      $s4,FIFO_BEFORE_STATUS($a0)
    sw      $s5,FIFO_MI_BEFORE($a0)
    sw      $s7,FIFO_OFFER_HI($a0)
    sw      $t2,FIFO_FIRST_HI($a0)
    sw      $t1,FIFO_FIRST_CURRENT($a0)
    sw      $t3,FIFO_FIRST_STATUS($a0)
    sw      $t4,FIFO_MI_AFTER($a0)
    sw      $t5,FIFO_AFTER_HI($a0)
    sw      $t6,FIFO_ADVANCE_LO($a0)
    sw      $t7,FIFO_ADVANCE_HI($a0)
    sw      $v1,FIFO_ADVANCE_CURRENT($a0)
.Lreturn:
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org accu_owner_fifo_program + FIFO_CODE_BYTES
accu_owner_fifo_program_end:
