    .set noreorder
    .set noat

    /* a0 = KSEG1 register, a1 = ALU value, a2 = sample, a3 = skew.
       Both load sites, both consumer sites, and all Count reads have
       identical positions relative to the start of a warmed cache line. */
    .macro read_clock name, first, second, adjacent
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    lui   $t8,%hi(.Lbegin\@)
    addiu $t8,$t8,%lo(.Lbegin\@)
    cache 0x14,0($t8)
    cache 0x14,32($t8)
    cache 0x14,64($t8)
    sync
.Lskew\@:
    addiu $a3,$a3,-1
    bnez  $a3,.Lskew\@
     nop
    .p2align 5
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
