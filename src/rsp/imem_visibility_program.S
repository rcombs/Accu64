/* Copied to IMEM at 0x520. Calls target row-tagged instruction slots. */
    .section .rodata
    .set push
    .set noreorder
    .set noat
    .balign 4
    .globl accu_rsp_imem_visibility_begin
    .globl accu_rsp_imem_visibility_end
accu_rsp_imem_visibility_begin:
    lw      $8, 0x100($0)        /* Aligned source address. */
    lw      $10, 0x104($0)       /* Zero for resident and drained controls. */
    beq     $10, $0, 1f
     ori    $6, $0, 0x1000
    mtc0    $6, $0               /* SP_MEM_ADDR. */
    mtc0    $8, $1               /* SP_DRAM_ADDR. */
    mtc0    $10, $2              /* SP_RD_LEN. */
1:
    or      $10, $0, $0          /* Byte offset of the current witness. */
2:
    lw      $6, 0x108($10)       /* Source cursor threshold, one per witness. */
    nop
    beq     $6, $0, 5f
     ori    $8, $0, 1
    beq     $6, $8, 4f
     nop
3:
    mfc0    $9, $1
    sltu    $8, $9, $6
    bne     $8, $0, 3b
     nop
4:
    mfc0    $8, $6               /* Busy before the taken calls. */
    sw      $8, 0($10)
    mfc0    $9, $1
    sw      $9, 4($10)
    .word   0x0c000020           /* JAL 0x080. LUI executes at the callee entry. */
    .word   0
    .word   0x0c0003e0           /* JAL 0xf80. LUI executes in the JR delay slot. */
    .word   0
    mfc0    $9, $1
    mfc0    $8, $6
    sw      $7, 8($10)
    sw      $29, 12($10)
    sw      $9, 16($10)
    sw      $8, 20($10)
    b       2b
     addiu  $10, $10, 24
5:
    break   0
accu_rsp_imem_visibility_end:
    .set pop
