#include "count_phase_gate.inc"
    .set noreorder
    .set noat

    /* a0 = KSEG1 register, a1 = ALU value, a2 = sample, a3 = requested CPU phase.
       Both load sites, both consumer sites, and all Count reads have
       identical positions relative to the start of a warmed cache line. */
    .macro read_clock name, first, second, adjacent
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
    b     .Lbegin\@
     nop
.Lbegin\@:
    mfc0  $t0,$9
    nop
    nop
    .if \first
    lw    $t3,0($a0)
    .else
    ori   $t3,$a1,0
    .endif
    .if \second
    lw    $t4,0($a0)
    .else
    ori   $t4,$a1,0
    .endif
    .if \adjacent
    addu  $t5,$t3,$t4
    .else
    nop
    .endif
    mfc0  $t1,$9
    nop
    nop
    .if \adjacent
    nop
    .else
    addu  $t5,$t3,$t4
    .endif
    mfc0  $t2,$9
    nop
    nop
    sw    $t0,0($a2)
    sw    $t1,4($a2)
    sw    $t2,8($a2)
    sw    $t3,12($a2)
    sw    $t4,16($a2)
    jr    $ra
     sw   $t5,20($a2)
    .p2align 5
.Lend\@:
    .end \name
    .endm

    read_clock vi_read_spaced_alu,      0,0,0
    read_clock vi_read_spaced_first,    1,0,0
    read_clock vi_read_spaced_second,   0,1,0
    read_clock vi_read_spaced_pair,     1,1,0
    read_clock vi_read_adjacent_alu,    0,0,1
    read_clock vi_read_adjacent_first,  1,0,1
    read_clock vi_read_adjacent_second, 0,1,1
    read_clock vi_read_adjacent_pair,   1,1,1
