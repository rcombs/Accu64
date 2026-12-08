    .section .rodata.tutorial_producer,"a",@progbits
    .set noreorder
    .balign 8
    .globl tutorial_producer, tutorial_yield_pc, tutorial_done_pc, tutorial_producer_end

    /* Bracket each RSP END instruction with progress in the private DMEM mailbox. */
    .macro offer index
    lw      $9, 4 + 4 * \index($0)
    ori     $10, $0, 1 + 2 * \index
    sw      $10, 16($0)
    mtc0    $9, $9
    addiu   $10, $10, 1
    sw      $10, 16($0)
    .endm

tutorial_producer:
    lw      $8, 0($0)
    mtc0    $8, $8
    offer   0
1:
    mfc0    $8, $4
    andi    $8, $8, 0x80    /* SIG0 is a live CPU yield request. */
    beqz    $8, 1b
     nop
    ori     $8, $0, 0x1000  /* SIG1 marks a yield. */
    mtc0    $8, $4
    break   0
tutorial_yield_pc:
    offer   1
2:
    mfc0    $8, $4
    andi    $8, $8, 0x400   /* SIG3 releases the final END in both arms. */
    beqz    $8, 2b
     nop
    offer   2
    ori     $8, $0, 0x4000  /* SIG2 marks final SP completion. */
    mtc0    $8, $4
    break   0
tutorial_done_pc:
    nop
tutorial_producer_end:
