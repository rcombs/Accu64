/* IMEM driver copied unchanged into each incoming row. The RSP writes
 * two independent cursor brackets into DMEM before the BREAKs. */
    .section .rodata
    .set push
    .set noreorder
    .balign 4
    .globl accu_imem_break_begin
    .globl accu_imem_break_end
accu_imem_break_begin:
    /* Keep the prior RDP work runnable briefly before the long DMA. */
    ori     $10, $0, 4096
0:
    addiu   $10, $10, -1
    bne     $10, $0, 0b
     nop
    lw      $8, 0x100($0)
    lw      $9, 0x104($0)
    beq     $9, $0, 1f
     ori    $10, $0, 0x1000
    mtc0    $10, $0              /* SP_MEM_ADDR selects IMEM. */
    mtc0    $8, $1
    mtc0    $9, $2
1:
    or      $10, $0, $0
2:
    mfc0    $8, $4
    andi    $8, $8, 0x80         /* SIG0 requests this BREAK. */
    beq     $8, $0, 2b
     nop
    mfc0    $8, $6
    sw      $8, 0($10)
    mfc0    $8, $1
    mfc0    $9, $0
    sw      $8, 4($10)
    sw      $9, 8($10)
    mfc0    $8, $1
    mfc0    $9, $6
    sw      $8, 12($10)
    sw      $9, 16($10)
    break   0
    b       2b
     addiu  $10, $10, 20
accu_imem_break_end:
    .set pop
