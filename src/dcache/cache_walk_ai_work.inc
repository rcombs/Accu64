#include "cpu/vr4300_reuse.h"
    .set noreorder
    .set noat
#define ACCU64_WEIGHTED_WALK_STAMP 1
    .section .text.accu_cpu_weighted_walk,"ax",@progbits
    .balign 32
    .globl accu_cpu_weighted_walk
    .ent accu_cpu_weighted_walk
accu_cpu_weighted_walk:
    li      $t3,CPU_WALK_STEPS
    move    $v0,$zero
    mfc0    $t4,$9
    nop
    nop
    nop
1:
    lw      $t0,4($a0)
    lw      $t1,8($a0)
    andi    $t0,$t0,7
    lw      $t2,12($a0)
    sllv    $t1,$t1,$t0
    xor     $t1,$t1,$t2
    sll     $t5,$v0,3
    srl     $v0,$v0,29
    or      $v0,$v0,$t5
    addu    $v0,$v0,$t1
    addiu   $t3,$t3,-1
    bnez    $t3,1b
     lw     $a0,0($a0)
    mfc0    $t5,$9
    nop
    nop
    nop
    subu    $t5,$t5,$t4
#ifdef ACCU64_WEIGHTED_WALK_STAMP
    /* The standalone observer needs the actual in-kernel Count anchor. */
    sw      $t4,12($a1)
#endif
    sw      $t5,0($a1)
    sw      $v0,4($a1)
    jr      $ra
     sw     $a0,8($a1)
    .end accu_cpu_weighted_walk
