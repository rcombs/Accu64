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

    /* #1022. a0 = sample, a1 = KSEG1 CPU data, a2 = arm, a3 = installed PC.
       Keep both cursor snapshots and the intervening loop in one image.
       The first cold call must not fetch code inside the cursor window. */
    .section .rodata.cpu_rsp_vi,"a",@progbits
    .balign 32
    .globl accu_cpu_rsp_vi, accu_cpu_rsp_vi_end
accu_cpu_rsp_vi:
    addiu   $t0,$a3,accu_cpu_rsp_vi_end-accu_cpu_rsp_vi
1:  cache   0x14,0($a3)
    addiu   $a3,$a3,32
    bne     $t0,$a3,1b
     nop
    .irp offset,0,16,32,48,64,80,92
    lw      $t0,\offset($a0)
    .endr
    sync
    lui     $t0,0xa404
    lui     $t1,0xa440
    lui     $t2,0xa410
    lui     $t3,0xa430
    mfc0    $t4,$9
    li      $t6,2000000
    addu    $t6,$t4,$t6
    ori     $t7,$zero,190
2:  lw      $t5,16($t1)
    mfc0    $t4,$9
    andi    $t5,$t5,0x3fe
    subu    $t8,$t4,$t6
    bgez    $t8,.Lvi_timeout
     nop
    bne     $t5,$t7,2b
     nop
3:  lw      $t5,16($t1)
    mfc0    $t4,$9
    andi    $t5,$t5,0x3fe
    subu    $t8,$t4,$t6
    bgez    $t8,.Lvi_timeout
     nop
    beq     $t5,$t7,3b
     addiu  $t8,$t5,-192
    bnez    $t8,.Lvi_timeout
     addiu  $t8,$a2,-2
    beqz    $t8,4f
     ori    $t5,$zero,1
    sw      $t5,16($t0)
    sync
4:
    .macro bw_gate age
1:  mfc0    $t5,$9
    nop
    subu    $t5,$t5,$t4
    sltiu   $t6,$t5,\age
    bnez    $t6,1b
     nop
    .endm

    .macro bw_cursor base
    sw      $t5,\base($a0)
    lw      $t5,16($t1)
    lw      $t6,16($t0)
    lw      $t7,4($t0)
    lw      $t8,0($t0)
    lw      $t9,4($t0)
    sw      $t5,\base+24($a0)
    sw      $t6,\base+8($a0)
    sw      $t7,\base+16($a0)
    sw      $t8,\base+12($a0)
    sw      $t9,\base+20($a0)
    lw      $t5,12($t2)
    lw      $t6,8($t2)
    lw      $t7,8($t3)
    mfc0    $t8,$9
    sw      $t5,\base+28($a0)
    sw      $t6,\base+32($a0)
    sw      $t7,\base+36($a0)
    subu    $t8,$t8,$t4
    sw      $t8,\base+4($a0)
    .endm

    bw_gate 512
    bw_cursor 0
    bw_gate 768
    move    $a3,$t5
    move    $v0,$zero
    move    $v1,$zero
    beqz    $a2,.Lpark
     nop
    .balign 32
    mfc0    $t5,$9
    nop
    nop
    nop
5:  andi    $t6,$v0,1023
    sll     $t6,$t6,2
    addu    $t6,$a1,$t6
    lw      $t7,0($t6)
    addiu   $v0,$v0,1
    xor     $v1,$v1,$t7
    mfc0    $t8,$9
    subu    $t8,$t8,$t5
    sltiu   $t9,$t8,CPU_RSP_BEAM_BUDGET
    bnez    $t9,5b
     nop
    b       .Lmeasured
     nop
.Lpark:
    mfc0    $t5,$9
    nop
    nop
    nop
6:  mfc0    $t8,$9
    subu    $t8,$t8,$t5
    sltiu   $t9,$t8,CPU_RSP_BEAM_BUDGET
    bnez    $t9,6b
     nop
.Lmeasured:
    sw      $t8,80($a0)
    sw      $v0,84($a0)
    sw      $v1,88($a0)
    bw_gate 12900
    bw_cursor 40
    jr      $ra
     move   $v0,$a3
.Lvi_timeout:
    jr      $ra
     move   $v0,$zero
    .balign 32
accu_cpu_rsp_vi_end:
