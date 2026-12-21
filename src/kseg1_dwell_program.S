#include "kseg1_dwell.h"
#include "kseg1_load.inc"

    .set noreorder
    .set noat
    .section .rodata.kseg1_dwell_program,"a",@progbits
    .balign 32
    .globl accu_kseg1_dwell_image

    /* NTSC CPU Count ticks for two and two hundred microseconds. */
    .equ SETTLE,93
    .equ EDGE_LIMIT,9375

    .macro settle scratch, deadline
    mfc0    \deadline,$9
    nop
    addiu   \deadline,\deadline,SETTLE
1:  mfc0    \scratch,$9
    nop
    subu    \scratch,\scratch,\deadline
    bltz    \scratch,1b
     nop
    .endm

/* a0: prime pointer, a1: pre-gate dwell, a2: scratch sample, a3: target.
   Keep the entire interval free of ordinary instruction and data refills. */
accu_kseg1_dwell_image:
    move    $t9,$a3
    move    $a3,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lprime-1b
    addiu   $t1,$t0,.Lend-.Lprime
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lw      $t5,DWELL_PAUSE($a2)
    lui     $t6,0xa470
    lui     $t7,2
    b       .Lprime
     nop

    .balign 32
.Lprime:
    mfc0    $v0,$9
    lw      $t3,0($a0)
    xori    $t3,$t3,0
    mfc0    $t4,$9
    move    $a0,$t9
    move    $t8,$a1
    addu    $a1,$t4,$a1
1:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$a1
    bgez    $t0,7f
     addiu  $t8,$t8,-1
    bnez    $t8,1b
     nop

7:  lw      $a1,16($t6)
    mfc0    $t8,$9
    lui     $t9,1
    and     $t0,$a1,$t7
    beqz    $t0,.Lfailed
     addiu  $t8,$t8,EDGE_LIMIT
2:  lw      $t0,16($t6)
    mfc0    $t1,$9
    xor     $t0,$t0,$a1
    and     $t0,$t0,$t9
    bnez    $t0,3f
     subu   $t1,$t1,$t8
    bltz    $t1,2b
     nop
    b       .Lfailed
     nop
3:  settle  $t0,$t1
    lw      $t8,16($t6)
    mfc0    $t9,$9
    and     $t0,$t8,$t7
    beqz    $t0,.Lfailed
     xor    $t0,$t8,$t7
    beqz    $t5,4f
     nop
    sw      $t0,16($t6)
    sync
4:  settle  $t0,$t1
    lw      $t8,16($t6)
    sll     $t1,$t5,17
    xor     $t0,$t8,$t1
    and     $t0,$t0,$t7
    beqz    $t0,.Lfailed
     move   $t5,$t9

    mfc0    $t9,$9
    kseg1_dependent_load
    and     $at,$t8,$t7
    bnez    $at,5f
     or     $at,$t8,$t7
    sw      $at,16($t6)
    sync
5:  mfc0    $at,$9
    lw      $t7,16($t6)
    sw      $v0,DWELL_PRIME_START($a2)
    sw      $t4,DWELL_PRIME_END($a2)
    sw      $t3,DWELL_PRIME_VALUE($a2)
    sw      $a1,DWELL_RI_BEFORE($a2)
    sw      $t5,DWELL_GATE_START($a2)
    sw      $t9,DWELL_ADJACENT($a2)
    sw      $t0,DWELL_LOAD_START($a2)
    sw      $v1,DWELL_LOAD_END($a2)
    sw      $t1,DWELL_VALUE($a2)
    sw      $t2,DWELL_CONSUMED($a2)
    sw      $t8,DWELL_RI_DURING($a2)
    sw      $at,DWELL_GATE_END($a2)
    sw      $t7,DWELL_RI_AFTER($a2)
    jr      $a3
     addiu  $v0,$zero,1

.Lfailed:
    /* The owning refresh service restores the original VI geometry. */
    lw      $t0,16($t6)
    and     $t1,$t0,$t7
    bnez    $t1,6f
     or     $t0,$t0,$t7
    sw      $t0,16($t6)
    sync
6:  jr      $a3
     move   $v0,$zero
    .balign 32
.Lend:
    .org accu_kseg1_dwell_image + DWELL_CODE_BYTES
