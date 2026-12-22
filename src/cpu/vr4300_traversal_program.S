#include "vr4300_reuse.h"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .section .text.accu_cpu_parse,"ax",@progbits
    /* Keep the launch outside the invalidated parser lines. No data
       access between the BANK edge and entry to either workload. */
    .macro walk_gate name
    .balign 32
    .globl \name
\name:
    la      $t0,\name
    la      $t1,8f
7:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,7b
     nop
    sru_refresh_poll
    move    $t8,$v0
    move    $t9,$t7
    addu    $t6,$t7,$a3
7:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,7b
     nop
    .balign 32
8:
    .endm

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
    walk_gate accu_cpu_parse_gate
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
    sw      $t4,12($a2)
    sw      $t8,16($a2)
    sw      $t9,20($a2)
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
    walk_gate accu_cpu_weighted_gate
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
    sw      $t4,12($a1)
    sw      $t8,16($a1)
    sw      $t9,20($a1)
    sw      $t5,0($a1)
    sw      $v0,4($a1)
    jr      $ra
     sw     $a0,8($a1)
    .end accu_cpu_weighted_walk
