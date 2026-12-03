#include "vr4300_reuse.h"

    .set noreorder
    .section .text.accu_reuse,"ax",@progbits

    /* a0 begins at the synthetic stack slot. a1 is an uncached result
     * record. The entire pointer chain and both store slots stay at fixed
     * PCs when any of the four data addresses change. */
    .macro reuse name, dirty
    .balign 32
    .globl \name
    .ent \name
\name:
    lui     $t0,%hi(1f)
    addiu   $t0,$t0,%lo(1f)
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    cache   0x14,64($t0)
    li      $t0,REUSE_ITERATIONS
    b       1f
     nop

    .balign 32
1:  mfc0    $t5,$9
    nop
    nop
    nop
2:  lw      $t1,0($a0)
    .if \dirty
      sw    $t0,8($a0)
    .else
      nop
    .endif
    lw      $t2,0($t1)
    ori     $t7,$t0,0x8000
    lw      $t3,0($t2)
    .if \dirty
      sw    $t7,8($t2)
    .else
      nop
    .endif
    addiu   $t0,$t0,-1
    bnez    $t0,2b
     lw     $a0,0($t3)
    sync
    mfc0    $t4,$9
    nop
    nop
    nop
    subu    $t4,$t4,$t5

    /* Sample backing before any C stack access can evict a dirty line. */
    lui     $t6,0x2000
    or      $t5,$a0,$t6
    or      $t6,$t2,$t6
    lw      $t5,8($t5)
    lw      $t6,8($t6)
    sw      $t4,0($a1)
    sw      $a0,4($a1)
    sw      $t1,8($a1)
    sw      $t2,12($a1)
    sw      $t3,16($a1)
    sw      $t5,20($a1)
    jr      $ra
     sw     $t6,24($a1)
    .end \name
    .endm

    reuse accu_reuse_clean,0
    reuse accu_reuse_dirty,1
