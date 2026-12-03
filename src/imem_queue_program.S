/* Copied to IMEM at 0x520 and preserved at that address in every row. */
    .section .rodata
    .set push
    .set noreorder
    .balign 4
    .globl accu_imem_queue_begin
    .globl accu_imem_queue_end
accu_imem_queue_begin:
    /* Let the CPU enter its polling loop before the first DMA. */
    ori     $10, $0, 2048
0:
    addiu   $10, $10, -1
    bne     $10, $0, 0b
     nop
    lw      $8, 0x100($0)
    lw      $9, 0x104($0)
    ori     $10, $0, 0x1000
    mtc0    $10, $0               /* Active read into IMEM. */
    mtc0    $8, $1
    addiu   $10, $0, -2           /* 256 x 4096, aligned 4088-byte skip. */
    mtc0    $10, $2
    ori     $10, $0, 256
1:
    addiu   $10, $10, -1
    bne     $10, $0, 1b
     nop
    ori     $10, $0, 0x1800
    mtc0    $10, $0               /* Queue a write from the final IMEM row. */
    mtc0    $9, $1
    ori     $10, $0, 2047
    mtc0    $10, $3
    mfc0    $10, $5
    sw      $10, 0x108($0)        /* RSP-side DMA_FULL immediately after issue. */
2:
    mfc0    $10, $6
    bne     $10, $0, 2b
     nop
    sw      $9, 0x10c($0)
3:
    mfc0    $10, $4
    andi    $10, $10, 0x80        /* CPU requests the only BREAK after drain. */
    beq     $10, $0, 3b
     nop
    break   0
accu_imem_queue_end:
    .set pop
