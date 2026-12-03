#include "cpu_rsp_timing.h"

    .set noreorder
    .section .text.accu_cpu_rsp_timing,"ax",@progbits

/* The arm changes only SP activity. Each VR4300 workload always uses the
 * same instruction addresses, loop count and cached data addresses. */
    .macro probe name,mixed
    .balign 32
    .globl \name
    .ent \name
\name:
    lui     $t3,%hi(1f)
    addiu   $t3,$t3,%lo(1f)
    cache   0x14,0($t3)
    cache   0x14,32($t3)
    cache   0x14,64($t3)
    li      $t2,CPU_RSP_ITERATIONS
    .if \mixed
      lw    $t0,0($a0)
      lw    $t1,16($a0)
    .else
      li    $t0,0x151
      li    $t1,0x269
    .endif
    b       1f
     nop

    .balign 32
1:  mfc0    $t4,$9
    nop
    nop
    nop
2:
    .if \mixed
      lw    $t0,0($a0)
      lw    $t1,16($a0)
    .else
      addu  $t5,$t0,$t1
      xor   $t6,$t0,$t1
    .endif
    addiu   $t0,$t0,1
    addiu   $t1,$t1,3
    .if \mixed
      sw    $t0,0($a0)
      sw    $t1,16($a0)
    .else
      addu  $t5,$t5,$t1
      xor   $t6,$t6,$t0
    .endif
    addiu   $t2,$t2,-1
    bnez    $t2,2b
     nop
    sync
    mfc0    $t3,$9
    nop
    nop
    nop
    subu    $v0,$t3,$t4
    sw      $t0,0($a1)
    jr      $ra
     sw     $t1,4($a1)
    .end \name
    .endm

    probe accu_cpu_rsp_compute,0
    probe accu_cpu_rsp_mixed,1

    .balign 32
    .globl accu_cpu_rsp_uncached
    .ent accu_cpu_rsp_uncached
accu_cpu_rsp_uncached:
    lui     $t0,%hi(1f)
    addiu   $t0,$t0,%lo(1f)
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    cache   0x14,64($t0)
    li      $v0,0
    li      $t4,0
    b       1f
     nop

    .balign 32
1:  mfc0    $t5,$9
    nop
    nop
    nop
2:  andi    $t0,$v0,1023
    sll     $t0,$t0,2
    addu    $t0,$a0,$t0
    lw      $t1,0($t0)
    addiu   $v0,$v0,1
    xor     $t4,$t4,$t1
    mfc0    $t2,$9
    subu    $t2,$t2,$t5
    sltiu   $t3,$t2,CPU_RSP_BEAM_BUDGET
    bnez    $t3,2b
     nop
    sw      $t2,0($a1)
    jr      $ra
     sw     $t4,0($a2)
    .end accu_cpu_rsp_uncached

    /* Fixed-budget parked control. Like the matching read loop it executes
     * entirely from the warmed I-cache and uses Count as the only clock. */
    .balign 32
    .globl accu_cpu_rsp_parked
    .ent accu_cpu_rsp_parked
accu_cpu_rsp_parked:
    lui     $t0,%hi(1f)
    addiu   $t0,$t0,%lo(1f)
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    b       1f
     nop

    .balign 32
1:  mfc0    $t0,$9
    nop
    nop
    nop
2:  mfc0    $t1,$9
    subu    $v0,$t1,$t0
    sltiu   $t2,$v0,CPU_RSP_BEAM_BUDGET
    bnez    $t2,2b
     nop
    jr      $ra
     nop
    .end accu_cpu_rsp_parked
