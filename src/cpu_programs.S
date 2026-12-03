    .set noreorder
    .set noat

    /* Each warm cached sequence has the same 192 instruction fetches between
     * Count stamps. Only the producer opcode / position of the bubble changes.
     * $t0 is consumed by OR immediately or after one unrelated instruction. */
    .macro count_program name, source, gap
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    ori $t2,$zero,33
    addiu $t3,$zero,-1
    or $t4,$zero,$zero
    .p2align 5
1:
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
    subu $v0,$t7,$t6
    /* All 33 calls' worth of measurements stay in this contiguous routine.
     * No separate caller can replace an instruction line between samples.
     * The first iteration warms the whole measurement and update loop. */
    ori $t5,$zero,33
    beq $t2,$t5,4f
     sltu $t8,$v0,$t3
    beqz $t8,2f
     nop
    or $t3,$v0,$zero
2:
    sltu $t8,$t4,$v0
    beqz $t8,4f
     nop
    or $t4,$v0,$zero
4:
    addiu $t2,$t2,-1
    bnez $t2,1b
     nop
    sw $t3,0($a0)
    jr $ra
     sw $t4,4($a0)
    .end \name
    .endm

    count_program accu_count_or_adjacent, 0, 0
    count_program accu_count_or_gap, 0, 1
    count_program accu_count_prid_adjacent, 15, 0
    count_program accu_count_prid_gap, 15, 1
    count_program accu_count_count_adjacent, 9, 0
    count_program accu_count_count_gap, 9, 1
