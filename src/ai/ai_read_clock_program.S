#include "contention/mmio_read_gate.inc"
    .set noreorder
    .set noat

    /* a0 = KSEG1 address, a1 = ALU control, a2 = sample, a3 = requested CPU phase.
       Both bodies place every timestamp and the dependent consume
       at the same offsets in explicitly warmed I-cache lines. */
    .macro read_clock name, load
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    mmio_read_gate .Lend\@
    mfc0  $t0,$9
    .if \load
    lw    $t3,0($a0)
    .else
    ori   $t3,$a1,0
    .endif
    mfc0  $t1,$9
    addu  $t4,$t3,$a1
    mfc0  $t2,$9
    nop
    sw    $t0,0($a2)
    sw    $t1,4($a2)
    sw    $t2,8($a2)
    sw    $t3,12($a2)
    jr    $ra
     sw   $t4,16($a2)
    .p2align 5
.Lend\@:
    .end \name
    .endm

    read_clock ai_read_alu,0
    read_clock ai_read_lw,1
