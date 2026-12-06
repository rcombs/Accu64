    .set noreorder
    .set noat

    /* a0 = KSEG1 address, a1 = ALU control, a2 = sample, a3 = skew.
       Both bodies place every timestamp and the dependent consume
       at the same offsets in explicitly warmed I-cache lines. */
    .macro read_clock name, load
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    lui   $t8,%hi(.Ltimed\@)
    addiu $t8,$t8,%lo(.Ltimed\@)
    cache 0x14,0($t8)
    cache 0x14,32($t8)
    sync
.Lskew\@:
    addiu $a3,$a3,-1
    bnez  $a3,.Lskew\@
     nop
    .p2align 5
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
    .end \name
    .endm

    read_clock ai_read_alu,0
    read_clock ai_read_lw,1
