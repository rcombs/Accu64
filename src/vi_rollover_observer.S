#include "vi_rollover_observer_layout.h"

    .set noreorder
    .set noat
    .section .rodata.vi_rollover_observer,"a",@progbits
    .balign 32
    .globl accu_vi_rollover_observer

/* a0: live edge with the previous sample, a1: absolute Count deadline,
 * a2: requested event bits. Keep both samples in registers until exit.
 * A zero result returns the bracket spanning the deadline.
 *
 * Count and MI polling follow the VR4300 User's Manual sections 4.9
 * and 11.3.2. Unsigned order detects the native Count rollover. */
accu_vi_rollover_observer:
    move    $t8,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lbegin-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Lbegin
     move   $ra,$t8

    .balign 32
.Lbegin:
    lui     $a3,0xa440
    lw      $t0,0($a0)
    lw      $t1,4($a0)
    lw      $t2,8($a0)
    lw      $t3,12($a0)
    lw      $t4,16($a0)
.Lpoll:
    mfc0    $t5,$9
    lw      $t7,16($a3)
    lui     $v1,0xa430
    lw      $t8,8($v1)
    lw      $t9,16($a3)
    mfc0    $t6,$9
    andi    $v0,$t2,0x3fe
    sltiu   $v0,$v0,520
    andi    $v1,$t7,0x3fe
    sltiu   $v1,$v1,3
    xori    $v0,$v0,1
    and     $v0,$v0,$v1
    sltu    $v1,$t6,$t1
    sll     $v1,$v1,2
    or      $v0,$v0,$v1
    andi    $v1,$t8,8
    srl     $v1,$v1,2
    or      $v0,$v0,$v1
    andi    $v1,$t8,4
    sll     $v1,$v1,1
    or      $v0,$v0,$v1
    and     $v0,$v0,$a2
    bnez    $v0,.Lreturn
     subu   $v1,$t6,$a1
    bgez    $v1,.Lreturn
     nop
    move    $t0,$t5
    move    $t1,$t6
    move    $t2,$t7
    move    $t3,$t8
    b       .Lpoll
     move   $t4,$t9
.Lreturn:
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    sw      $t6,24($a0)
    sw      $t7,28($a0)
    sw      $t8,32($a0)
    jr      $ra
     sw     $t9,36($a0)
    .balign 32
.Lend:
    .org accu_vi_rollover_observer + VI_ROLLOVER_OBSERVER_BYTES
