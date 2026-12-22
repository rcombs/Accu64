/* Target blocks have the same schedule and leave distinct operand tags. */
    .section .rodata
    .set push
    .set noreorder
    .balign 4

    .macro branch_program lane
    .globl accu_imem_branch\lane, accu_imem_branch_slot\lane, accu_imem_branch_end\lane
accu_imem_branch\lane:
    ori     $10, $0, 2048
1:
    addiu   $10, $10, -1
    bne     $10, $0, 1b
     nop
    lw      $8, 0x100($0)
    lw      $9, 0x104($0)
    lw      $11, 0x108($0)
    ori     $10, $0, 0x1000
    mtc0    $10, $0
    mtc0    $8, $1
    beq     $9, $0, 2f
     addiu  $10, $0, -2
    mtc0    $10, $2
2:
    ori     $10, $0, 2048
    or      $15, $0, $0
    .if \lane
    nop
    .endif
3:
    addiu   $10, $10, -1
accu_imem_branch_slot\lane:
    bne     $11, $0, 4f        /* Both outcomes resume at the same PC. */
     nop
4:
    beq     $0, $0, 6f
     ori    $9, $0, 0x4000
5:
    beq     $0, $0, 6f
     ori    $9, $0, 0x8000
6:
    bne     $10, $0, 3b
     addiu  $15, $15, 1
    mfc0    $12, $6
    mfc0    $13, $1
    mfc0    $10, $6
    sw      $12, 0x10c($0)
    sw      $13, 0x110($0)
    sw      $10, 0x114($0)
    or      $15, $15, $9
    sw      $15, 0x118($0)
    break   0
accu_imem_branch_end\lane:
    .endm

    branch_program 0
    branch_program 1
    .set pop
