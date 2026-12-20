#include "count_phase_gate.inc"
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
    /* Warm the gate and complete body, then select the opening CPU
       clock modulo six without an intervening stack or data access. */
    la    $t8,.Lgate\@
    la    $t9,.Lend\@
1:  cache 0x14,0($t8)
    addiu $t8,$t8,32
    bne   $t8,$t9,1b
     nop
    sync
    la    $t9,.Lbranch\@
    b     .Lgate\@
     nop
    .p2align 5
.Lgate\@:
    accu_count_phase_jump
    .p2align 5
    nop
    .rept 5
    nop
    .endr
.Lbranch\@:
    b     .Ltimed\@
     nop
.Ltimed\@:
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
