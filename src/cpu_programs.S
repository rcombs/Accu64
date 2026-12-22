    .set noreorder
    .set noat

    /* a0 = Count triplets, a1 = number of retained samples.
     * Each warm sequence has the same 192 instruction fetches between
     * the opening and closing stamps. The outer stamps recover the
     * half-ticks without changing the timed instruction sequence. */
    .macro count_program name, source, gap
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    addiu $t2,$a1,1
    .p2align 5
1:
    mfc0 $t3,$9
    nop
    nop
    mfc0 $t4,$9
    nop
    nop
    nop
    nop
    mfc0 $t6,$9
    nop
    nop
    .rept 64
      .if \source == 0
        ori $t0,$zero,0
      .else
        mfc0 $t0,$\source
      .endif
      .if \gap
        nop
        or $t1,$t0,$zero
      .else
        or $t1,$t0,$zero
        nop
      .endif
    .endr
    mfc0 $t7,$9
    nop
    nop
    mfc0 $t8,$9
    nop
    nop
    mfc0 $t9,$9
    nop
    nop
    sw $t3,0($a0)
    sw $t4,4($a0)
    sw $t6,8($a0)
    sw $t7,12($a0)
    sw $t8,16($a0)
    sw $t9,20($a0)

    /* The next iteration overwrites the initial I-cache warm-up. */
    addiu $t2,$t2,-1
    beq $t2,$a1,1b
     nop
    bnez $t2,1b
     addiu $a0,$a0,24
    jr $ra
     nop
    .end \name
    .endm

    count_program accu_count_or_adjacent, 0, 0
    count_program accu_count_or_gap, 0, 1
    count_program accu_count_prid_adjacent, 15, 0
    count_program accu_count_prid_gap, 15, 1
    count_program accu_count_count_adjacent, 9, 0
    count_program accu_count_count_gap, 9, 1
