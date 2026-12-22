    .section .rodata.mailbox_producer,"a",@progbits
    .set noreorder
    .balign 8
    .globl mailbox_producer, mailbox_producer_end
mailbox_producer:
    lw      $8, 0($0)       /* Private mapped RDP START and END. */
    lw      $9, 4($0)
    mtc0    $8, $8
    mtc0    $9, $9
    ori     $8, $0, 0x4000  /* Final graphics completion sets SIG2. */
    mtc0    $8, $4
    break   0
    nop
mailbox_producer_end:
