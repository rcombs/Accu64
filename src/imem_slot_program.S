/* The driver is kept at IMEM 0x520 in every DMA row. */
    .section .rodata
    .set push
    .set noreorder
    .balign 4
    .globl accu_imem_slot_begin, accu_imem_slot_end
accu_imem_slot_begin:
    ori     $10, $0, 2048
1:
    addiu   $10, $10, -1
    bne     $10, $0, 1b
     nop
    lw      $8, 0x100($0)        /* Incoming RDRAM base. */
    lw      $9, 0x104($0)        /* Successor destination. */
    lw      $13, 0x108($0)       /* RSP source cursor target. */
    ori     $10, $0, 0x1000
    mtc0    $10, $0
    mtc0    $8, $1
    addiu   $10, $0, -2          /* 256 x 4096, aligned 4088-byte skip. */
    mtc0    $10, $2

    ori     $11, $0, 1
    ori     $14, $0, 0x7fc
2:
    mfc0    $8, $1
    sltu    $10, $8, $13
    bne     $10, $0, 2b
     nop
    mfc0    $10, $6
    jalr    $13, $14
     nop
    mfc0    $14, $1
    mfc0    $13, $6
    sw      $8, 0x110($0)
    sw      $10, 0x114($0)
    sw      $14, 0x118($0)
    sw      $13, 0x11c($0)
    sw      $12, 0x120($0)
    sw      $11, 0x124($0)

    or      $14, $12, $11
    andi    $14, $14, 0xf0      /* Keep every START within the private list bank. */
    lw      $8, 0x10c($0)
    addu    $14, $8, $14
    sw      $14, 0x128($0)
    mtc0    $14, $8
    addiu   $14, $14, 16
    mtc0    $14, $9
    mfc0    $14, $9
    sw      $14, 0x12c($0)

    ori     $10, $0, 0x1800
    mtc0    $10, $0
    mtc0    $9, $1
    ori     $10, $0, 2047
    mtc0    $10, $3
    mfc0    $10, $5
    sw      $10, 0x130($0)
3:
    mfc0    $10, $6
    bne     $10, $0, 3b
     nop
    break   0
accu_imem_slot_end:

    /* These two instructions straddle the 128-byte boundary at 0x800.
       The return stays at the same addresses in both versions. */
    .globl accu_imem_slot_resident, accu_imem_slot_replacement
accu_imem_slot_resident:
    sll     $12, $11, 4
    sll     $11, $11, 6
    jr      $13
     nop
accu_imem_slot_replacement:
    sll     $12, $11, 5
    sll     $11, $11, 7
    jr      $13
     nop
    .set pop
