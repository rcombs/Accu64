    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_timing.rdp_read_width,"ax",@progbits
    .balign 32

    /* Fill the selected line before entering the Count gate. All four
       entries occupy distinct consecutive I-cache indices. Tail-call the
       sample without changing the original return PC or using the stack. */
    .globl accu_rdp_read_width_at
    .type accu_rdp_read_width_at,@function
accu_rdp_read_width_at:
    cache   0x14,0($a0)
    move    $t9,$a0
    move    $a0,$a1
    move    $a1,$a2
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a3
    bltz    $t0,1b
     nop
    jr      $t9
     nop
    .size accu_rdp_read_width_at,.-accu_rdp_read_width_at

    .macro sample name, operation
    .balign 32
    .globl \name
    .type \name,@function
\name:
    mfc0    $t0,$9
    .ifc \operation,or
    or      $t1,$a0,$zero
    .else
    \operation $t1,0($a0)
    .endif
    xori    $t1,$t1,0x1357
    mfc0    $t2,$9
    sw      $t0,0($a1)
    sw      $t2,4($a1)
    jr      $ra
     sw     $t1,8($a1)
    .size \name,.-\name
    .if (.-\name) != 32
    .error "Timed load must fit in a single I-cache line"
    .endif
    .endm

    sample accu_rdp_read_width_sham, or
    sample accu_rdp_read_width_lhu, lhu
    sample accu_rdp_read_width_lw, lw
