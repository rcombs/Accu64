/* Copied into IMEM. All instructions and DPC ranges are private to this test. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_dma_pair_begin
    .globl accu_dma_pair_writer
    .globl accu_dma_pair_end
accu_dma_pair_begin:
    lw      $1, 0x100($0)       /* Source of first DMA, second starts eight bytes later. */
    lw      $3, 0x104($0)       /* Base of the private DPC ranges. */
    lw      $4, 0x108($0)       /* Post-drain spacing. */
    lw      $7, 0x10c($0)       /* Wait for IMEM drain before fetching the gate. */
    mtc0    $0, $0
    mtc0    $1, $1
    addiu   $2, $0, -2
    mtc0    $2, $2
1:
    mfc0    $5, $6
    bne     $5, $0, 1b
     nop
    lw      $5, 0($0)
    lw      $6, 0xffc($0)
    sw      $5, 0x700($0)
    sw      $6, 0x704($0)
    ori     $5, $0, 0x1000      /* SET_SIG1. */
    mtc0    $5, $4
2:
    mfc0    $5, $4
    andi    $5, $5, 0x80
    beq     $5, $0, 2b
     nop
    ori     $5, $0, 0x200       /* CLEAR_SIG0. */
    mtc0    $5, $4
    beq     $4, $0, 4f
     nop
3:
    addiu   $4, $4, -1
    bne     $4, $0, 3b
     nop
4:
    ori     $5, $0, 0x13f0
    mtc0    $5, $0
    addiu   $1, $1, 8
    mtc0    $1, $1
    mtc0    $2, $2
    beq     $7, $0, 6f
     nop
5:
    mfc0    $5, $6
    bne     $5, $0, 5b
     nop
6:
    .word   0x080001f8          /* J 0x7e0, the resident or copied gate. */
    nop
accu_dma_pair_writer:
    sw      $6, 0x708($0)       /* Capture the selected operand before offering START. */
    addu    $3, $3, $6
    mtc0    $3, $8              /* DPC_START. */
    ori     $5, $0, 0x4000      /* SET_SIG2 qualifies the START offer. */
    mtc0    $5, $4
7:
    mfc0    $5, $4
    andi    $5, $5, 0x80
    beq     $5, $0, 7b
     nop
    addiu   $3, $3, 8
    mtc0    $3, $9              /* DPC_END, first command only. */
8:
    mfc0    $5, $4
    andi    $5, $5, 0x80
    bne     $5, $0, 8b
     nop
    addiu   $3, $3, 8
    mtc0    $3, $9              /* DPC_END, including FullSync. */
    break   0
accu_dma_pair_end:
    .set pop
