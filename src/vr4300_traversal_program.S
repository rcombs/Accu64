#include "vr4300_reuse.h"

    .set noreorder
    .section .text.accu_cpu_parse,"ax",@progbits
    .macro record bank, offset
    lw      $t0,\offset+4(\bank)
    lw      $t1,\offset+8(\bank)
    andi    $t0,$t0,7
    lw      $t2,\offset+12(\bank)
    sllv    $t1,$t1,$t0
    xor     $t1,$t1,$t2
    addu    $v0,$v0,$t1
    .endm

    /* Two banks with the same stride. Code and instructions are identical
       for both cache layouts and both I-cache preparations. */
    .balign 32
    .globl accu_cpu_walk_parse
    .ent accu_cpu_walk_parse
accu_cpu_walk_parse:
    li      $t3,CPU_WALK_NODES/16
    move    $v0,$zero
    mfc0    $t4,$9
    nop
    nop
    nop
1:
    .set offset,0
    .rept 8
      record $a0,offset
      record $a1,offset
      .set offset,offset+32
    .endr
    addiu   $t3,$t3,-1
    addiu   $a0,$a0,256
    bnez    $t3,1b
     addiu  $a1,$a1,256
    mfc0    $t5,$9
    nop
    nop
    nop
    subu    $t5,$t5,$t4
    sw      $t5,0($a2)
    sw      $v0,4($a2)
    jr      $ra
     sw     $a0,8($a2)
    .end accu_cpu_walk_parse
    .balign 32
    .globl accu_cpu_walk_parse_end
accu_cpu_walk_parse_end:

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
