#include "../../tests/workload_irq_phase/layout.h"

    .set noreorder
    .text

    /* a0 is an uncached service record. a1 is the masked kernel Status.
       C has already observed the pending level at an explicit checkpoint. */
    .balign 32
    .globl phase_irq, phase_irq_wait, phase_irq_wait_end
    .ent phase_irq
phase_irq:
    mfc0    $t0,$9
    addiu   $t1,$t0,4096
    ori     $t2,$a1,0x401
    mtc0    $t2,$12
phase_irq_wait:
    nop
    nop
    nop
1:
    mfc0    $t0,$9
    subu    $t2,$t0,$t1
    bltz    $t2,1b
     nop
    mtc0    $a1,$12
phase_irq_wait_end:
    nop
    nop
    nop
    jr      $ra
     move   $v0,$zero
    .end phase_irq

    .balign 32
    .globl phase_irq_vector, phase_irq_exit
    .ent phase_irq_vector
phase_irq_vector:
    /* The installed vector reads Count into k1 in its branch delay slot. */
    sw      $k1,IRQ_ENTRY($a0)
    mfc0    $t0,$12
    mfc0    $t1,$13
    mfc0    $t2,$14
    sw      $t0,IRQ_STATUS($a0)
    sw      $t1,IRQ_CAUSE($a0)
    sw      $t2,IRQ_EPC($a0)
    lui     $t0,0xa430
    mfc0    $t1,$9
    lw      $t2,8($t0)
    mfc0    $t3,$9
    sw      $t1,IRQ_MI_LO($a0)
    sw      $t2,IRQ_MI($a0)
    sw      $t3,IRQ_MI_HI($a0)
    lui     $t1,0xa440
    lw      $t3,16($t1)
    sw      $t3,IRQ_BEAM($a0)
    lui     $t4,0xa404
    lw      $t3,16($t4)
    sw      $t3,IRQ_SP($a0)

    andi    $t3,$t2,8
    beqz    $t3,2f
     nop
    sw      $zero,16($t1)
2:
    andi    $t3,$t2,1
    beqz    $t3,3f
     addiu  $t5,$zero,8
    sw      $t5,16($t4)
3:
    sync
    lw      $t3,8($t0)
    sw      $t3,IRQ_ACKED_MI($a0)
    lui     $t0,%hi(phase_irq_exit)
    addiu   $t0,$t0,%lo(phase_irq_exit)
    mtc0    $t0,$14
    ori     $t1,$a1,2
    mtc0    $t1,$12
    nop
    nop
    nop
    mfc0    $t0,$9
    sw      $t0,IRQ_BEFORE_ERET($a0)
    eret
     nop
phase_irq_exit:
    mfc0    $t0,$9
    mfc0    $t1,$12
    sw      $t0,IRQ_AFTER_ERET($a0)
    sw      $t1,IRQ_EXIT_STATUS($a0)
    jr      $ra
     addiu  $v0,$zero,1
    .end phase_irq_vector

    /* This is the first instruction of each dispatch of the worker.
       The dispatcher only attaches its stamp to a resumed slice. */
    .balign 32
    .globl phase_worker, phase_worker_end
    .ent phase_worker
phase_worker:
    mfc0    $t0,$9
    .rept LOADS_PER_SLICE
    lw      $t1,4($a1)
    lw      $a1,0($a1)
    addu    $a2,$a2,$t1
    .endr
    mfc0    $t2,$9
    sw      $t0,0($a0)
    sw      $t2,4($a0)
    sw      $a1,8($a0)
    jr      $ra
     sw     $a2,12($a0)
phase_worker_end:
    .end phase_worker

    /* Distinct schedulable peer with an independent checksum. */
    .balign 32
    .globl phase_peer
    .ent phase_peer
phase_peer:
    mfc0    $t0,$9
    move    $t1,$zero
    addiu   $t2,$zero,PEER_ROUNDS
4:
    addiu   $t2,$t2,-1
    bnez    $t2,4b
     addiu  $t1,$t1,9
    mfc0    $t3,$9
    sw      $t0,0($a0)
    sw      $t3,4($a0)
    jr      $ra
     sw     $t1,8($a0)
    .end phase_peer

    /* RSP scalar program. The branch target is relative to this image. */
    .balign 8
    .globl phase_rsp, phase_rsp_end
phase_rsp:
    ori     $t0,$zero,SP_ROUNDS
    move    $t1,$zero
5:
    addiu   $t0,$t0,-1
    bnez    $t0,5b
     addiu  $t1,$t1,7
    sw      $t1,0($zero)
    break   0
    nop
phase_rsp_end:
