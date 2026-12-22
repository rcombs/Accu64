#include "vr4300_reuse.h"
#include "rdram/sru_refresh_poll.inc"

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
    /* Remove unrelated tags at all three ring indices, including
     * shifted A. No more stack or cached data traffic until the ring. */
    li      $t0,-64
    and     $t0,$t0,$a0
    cache   0x01,0($t0)
    cache   0x01,16($t0)
    cache   0x01,32($t0)
    sync
    la      $t0,.Lgate\@
    la      $t1,.Lend\@
8:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,8b
     nop
    .balign 32
.Lgate\@:
    sru_refresh_poll
    bnez    $v1,9f
     move   $t9,$t7
    jr      $ra
     sw     $zero,0($a1)
9:  lui     $t8,0x2000
    or      $t8,$t8,$a0
    lw      $t8,0($t8)         /* Seed the primary page through KSEG1. */
7:  mfc0    $t8,$9
    subu    $t8,$t8,$t9
    sltiu   $t8,$t8,192
    bnez    $t8,7b
     nop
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
    move    $t8,$t5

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
    sw      $v0,36($a1)
    sw      $t9,40($a1)
    sw      $t8,44($a1)
    jr      $ra
     sw     $t6,24($a1)
.Lend\@:
    .end \name
    .endm

    reuse accu_reuse_clean,0
    reuse accu_reuse_dirty,1
